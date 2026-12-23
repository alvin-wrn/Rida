#include "platform/watcher.h"

#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define MAX_DIRS 60
#define QUIET_MS 400 /* a copy or a save makes many notifications */
#define BUFFER 16384 /* in DWORDs: 64 KB, the most a network folder allows */

typedef struct Watch {
    HANDLE dir, event;
    wchar_t *path;
    OVERLAPPED ov;
    int recursive, armed;
    DWORD buffer[BUFFER]; /* DWORD aligned, as the API demands */
} Watch;

static SRWLOCK lock = SRWLOCK_INIT;
static wchar_t *wanted[MAX_DIRS];
static int wanted_rec[MAX_DIRS], nwanted;
static HANDLE control, thread;
static volatile LONG quit;
static volatile LONG quiet = QUIET_MS;
static void (*notify)(void *);
static int (*matters)(const wchar_t *, const wchar_t *, int);

/* Whether anything that was notified is of interest. */
static int read_changes(Watch *w) {
    DWORD n = 0;
    /* nothing written: there were too many to tell, so anything may have changed */
    if (!GetOverlappedResult(w->dir, &w->ov, &n, FALSE) || !n || !w->recursive) return 1;
    for (const u8 *p = (const u8 *)w->buffer;;) {
        const FILE_NOTIFY_INFORMATION *f = (const void *)p;
        wchar_t name[1024];
        size_t len = K_MIN(f->FileNameLength / sizeof(wchar_t), K_COUNT(name) - 1);
        memcpy(name, f->FileName, len * sizeof(wchar_t));
        name[len] = 0;
        if (matters(w->path, name, f->Action == FILE_ACTION_MODIFIED)) return 1;
        if (!f->NextEntryOffset) return 0;
        p += f->NextEntryOffset;
    }
}

static int arm(Watch *w) {
    memset(&w->ov, 0, sizeof(w->ov));
    w->ov.hEvent = w->event;
    ResetEvent(w->event);
    w->armed = ReadDirectoryChangesW(w->dir, w->buffer, sizeof(w->buffer), w->recursive,
                                     FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                                         FILE_NOTIFY_CHANGE_SIZE,
                                     NULL, &w->ov, NULL);
    return w->armed;
}

static void drop(Watch *w) {
    DWORD n;
    if (w->armed) {
        CancelIoEx(w->dir, &w->ov);
        GetOverlappedResult(w->dir, &w->ov, &n, TRUE); /* the buffer must outlive the request */
    }
    CloseHandle(w->dir);
    CloseHandle(w->event);
    k_free(w->path);
    k_free(w);
}

static DWORD WINAPI run(void *arg) {
    Watch *w[MAX_DIRS];
    int n = 0, pending = 0;
    ULONGLONG tell_at = 0;
    (void)arg;
    for (;;) {
        HANDLE hs[MAX_DIRS + 1];
        hs[0] = control;
        for (int i = 0; i < n; i++) hs[i + 1] = w[i]->event;
        /* counted from the first change: a drive that never rests must not
         * put it off for ever */
        ULONGLONG now = GetTickCount64();
        DWORD wait = !pending ? INFINITE : now >= tell_at ? 0 : (DWORD)(tell_at - now);
        DWORD r = WaitForMultipleObjects((DWORD)n + 1, hs, FALSE, wait);
        if (quit) break;
        if (r == WAIT_TIMEOUT) {
            pending = 0;
            ui_post(notify, NULL);
        } else if (r == WAIT_OBJECT_0) {
            for (int i = 0; i < n; i++) drop(w[i]);
            n = 0;
            AcquireSRWLockShared(&lock);
            for (int i = 0; i < nwanted; i++) {
                /* sharing everything: watching must not get in anyone's way */
                HANDLE d = CreateFileW(wanted[i], FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
                if (d == INVALID_HANDLE_VALUE) continue;
                Watch *x = k_alloc(sizeof(*x));
                x->dir = d;
                x->path = path_dup(wanted[i]);
                x->event = CreateEventW(NULL, TRUE, FALSE, NULL);
                x->recursive = wanted_rec[i];
                if (arm(x)) w[n++] = x;
                else drop(x);
            }
            ReleaseSRWLockShared(&lock);
            app_log("watching %d folders", n);
        } else if (r > WAIT_OBJECT_0 && r <= WAIT_OBJECT_0 + (DWORD)n) {
            int i = (int)(r - WAIT_OBJECT_0) - 1;
            w[i]->armed = 0;
            if (read_changes(w[i]) && !pending) {
                pending = 1;
                tell_at = GetTickCount64() + (ULONGLONG)quiet;
            }
            if (!arm(w[i])) { /* folder deleted or drive removed */
                drop(w[i]);
                w[i] = w[--n];
            }
        } else {
            break;
        }
    }
    for (int i = 0; i < n; i++) drop(w[i]);
    return 0;
}

void watcher_quiet(int ms) { InterlockedExchange(&quiet, ms); }

void watcher_start(void (*changed)(void *), int (*filter)(const wchar_t *, const wchar_t *, int)) {
    notify = changed;
    matters = filter;
    control = CreateEventW(NULL, FALSE, FALSE, NULL);
    thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
}

void watcher_stop(void) {
    if (!thread) return;
    InterlockedExchange(&quit, 1);
    SetEvent(control);
    WaitForSingleObject(thread, 2000);
}

void watcher_set(wchar_t *const *dirs, const int *recursive, int n) {
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < nwanted; i++) k_free(wanted[i]);
    nwanted = K_MIN(n, MAX_DIRS);
    for (int i = 0; i < nwanted; i++) {
        wanted[i] = path_dup(dirs[i]);
        wanted_rec[i] = recursive[i];
    }
    ReleaseSRWLockExclusive(&lock);
    SetEvent(control);
}
