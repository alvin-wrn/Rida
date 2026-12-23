#include "library/walk.h"

#include "addons/formats.h"
#include "core/paths.h"
#include "library/roots.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define THREADS 8 /* at most: they wait for the disk more than they work */
#define MAX_DEPTH 48
#define CLOUD_ATTRIBUTES (0x00001000 | 0x00040000 | 0x00400000) /* offline, recall on open, recall on data access */
#define TAG_IS_LINK 0x20000000                                  /* the folder is really somewhere else */

typedef struct Dir {
    wchar_t *path;
    int depth;
} Dir;

typedef struct Walk {
    SRWLOCK lock, report;
    CONDITION_VARIABLE more;
    Dir *v;
    int n, cap, busy, rules;
    long visited;
    void (*found)(void *, const FoundFile *);
    void *user;
    volatile long *cancel;
} Walk;

static void push(Walk *w, wchar_t *path, int depth) {
    Dir d = {path, depth};
    AcquireSRWLockExclusive(&w->lock);
    K_PUSH(w->v, w->n, w->cap, d);
    ReleaseSRWLockExclusive(&w->lock);
    WakeConditionVariable(&w->more);
}

static void visit(Walk *w, const Dir *dir) {
    wchar_t *pat = path_join(dir->path, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        if (d.cFileName[0] == L'.' || d.cFileName[0] == L'~') continue; /* "~$x.docx": Word's lock files */
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            /* the folders of OneDrive are marked too, but they are where they seem to be */
            int link = (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 & TAG_IS_LINK);
            if (link || dir->depth >= MAX_DEPTH) continue;
            wchar_t *sub = path_join(dir->path, d.cFileName);
            if (w->rules && roots_excluded(sub)) k_free(sub);
            else push(w, sub, dir->depth + 1);
            continue;
        }
        char ext[16];
        path_extension(d.cFileName, ext, sizeof(ext));
        if (!format_knows(ext)) continue;
        FoundFile f = {dir->path, d.cFileName, ext, (u64)d.nFileSizeHigh << 32 | d.nFileSizeLow,
                       (u64)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime,
                       (d.dwFileAttributes & CLOUD_ATTRIBUTES) != 0};
        AcquireSRWLockExclusive(&w->report);
        w->found(w->user, &f);
        ReleaseSRWLockExclusive(&w->report);
    } while (!*w->cancel && FindNextFileW(h, &d));
    FindClose(h);
}

static DWORD WINAPI run(void *arg) {
    Walk *w = arg;
    AcquireSRWLockExclusive(&w->lock);
    for (;;) {
        while (!w->n && w->busy) SleepConditionVariableSRW(&w->more, &w->lock, INFINITE, 0);
        if (!w->n) break; /* nobody is left who could find more */
        Dir d = w->v[--w->n];
        w->busy++;
        w->visited++;
        ReleaseSRWLockExclusive(&w->lock);
        if (!*w->cancel) visit(w, &d);
        k_free(d.path);
        AcquireSRWLockExclusive(&w->lock);
        w->busy--;
        if (!w->busy && !w->n) WakeAllConditionVariable(&w->more);
    }
    ReleaseSRWLockExclusive(&w->lock);
    return 0;
}

long walk_documents(wchar_t *const *dirs, int n, int rules, void (*found)(void *, const FoundFile *), void *user, volatile long *cancel) {
    static volatile long never;
    HANDLE t[THREADS - 1];
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int nt = 0, threads = K_CLAMP((int)si.dwNumberOfProcessors / 2, 2, THREADS);
    Walk w;
    memset(&w, 0, sizeof(w));
    InitializeSRWLock(&w.lock);
    InitializeSRWLock(&w.report);
    InitializeConditionVariable(&w.more);
    w.rules = rules;
    w.found = found;
    w.user = user;
    w.cancel = cancel ? cancel : &never;
    for (int i = n - 1; i >= 0; i--) /* the last one in is the first one out */
        if (!rules || !roots_excluded(dirs[i])) push(&w, path_dup(dirs[i]), 0);
    for (int i = 0; i < threads - 1; i++) {
        t[nt] = CreateThread(NULL, 0, run, &w, 0, NULL);
        if (t[nt]) SetThreadPriority(t[nt++], THREAD_PRIORITY_BELOW_NORMAL);
    }
    run(&w);
    for (int i = 0; i < nt; i++) {
        WaitForSingleObject(t[i], INFINITE);
        CloseHandle(t[i]);
    }
    k_free(w.v);
    return w.visited;
}
