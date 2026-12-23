#include "addons/guard.h"

#include "addons/addons.h"
#include "core/crash.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "platform/window.h"
#include "ui/ui.h"

#include <stdio.h>

#define SLOW 100   /* ms: it can be felt */
#define AWFUL 1000 /* one is enough to say so */
#define STUCK 4000

static const char *volatile now_id;
static volatile LONG64 now_since; /* ms */
static volatile LONG serial;      /* another number, another call */
static DWORD ui_thread;

static struct { const char *id; int worst, times, told; } slow[64];
static int nslow;

static u64 ticks(void) { return GetTickCount64(); }

static void note(const char *id, int ms) {
    int i = 0;
    while (i < nslow && strcmp(slow[i].id, id)) i++;
    if (i == nslow) {
        if (nslow == K_COUNT(slow)) return;
        slow[nslow++].id = id;
    }
    slow[i].worst = K_MAX(slow[i].worst, ms);
    slow[i].times++;
    if (slow[i].times < 20) app_log("extension %s held the window %d ms", id, ms);
    const Addon *a = addons_find(id);
    if (slow[i].told || !a || (slow[i].times < 3 && ms < AWFUL)) return;
    char s[256];
    slow[i].told = 1;
    ui_toast(tr_fill(s, sizeof(s), T(EXTENSION_SLOW), a->name, NULL));
}

GuardCall guard_enter(const char *id) {
    GuardCall before = {now_id, (u64)now_since};
    now_since = (LONG64)ticks();
    now_id = id;
    window_pumped(1);
    InterlockedIncrement(&serial);
    return before;
}

void guard_leave(GuardCall before) {
    int ms = (int)(ticks() - (u64)now_since);
    const char *id = now_id;
    now_id = before.id;
    now_since = (LONG64)(before.id ? ticks() : 0); /* what this one took is not the fault of the one around */
    InterlockedIncrement(&serial);
    /* with a dialog of its own the window is alive, and the time is the reader's */
    if (ms >= SLOW && !window_pumped(0)) note(id, ms);
}

int guard_worst(const char *id) {
    for (int i = 0; i < nslow; i++)
        if (!strcmp(slow[i].id, id)) return slow[i].worst;
    return 0;
}

/* ---- one that never returns, or that crashes ---- */

static wchar_t *mark(void) { return path_join(path_data_dir(), L"blamed.txt"); }

static void blame(const char *id) {
    wchar_t *p = mark();
    DWORD n;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, id, (DWORD)strlen(id), &n, NULL);
        CloseHandle(h);
    }
    k_free(p);
}

static void on_crash(void) {
    const char *id = now_id;
    if (!id || GetCurrentThreadId() != ui_thread) return;
    app_log("it was in the extension %s", id);
    blame(id);
}

static DWORD WINAPI watch(void *arg) {
    LONG asked = 0;
    (void)arg;
    for (;;) {
        DWORD_PTR r;
        Sleep(500);
        LONG n = serial;
        const char *id = now_id;
        u64 since = (u64)now_since;
        if (!id || n == asked || n != serial || ticks() - since < STUCK) continue;
        if (SendMessageTimeoutW(window_handle(), WM_NULL, 0, 0, SMTO_BLOCK, 500, &r) || n != serial) continue;
        asked = n;
        app_log("extension %s does not return", id);
        char s[512];
        wchar_t *w = k_utf8_to_wide(tr_fill(s, sizeof(s), T(EXTENSION_STUCK), id, NULL));
        int answer = MessageBoxW(NULL, w, L"R\u012Bd\u0101", MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        k_free(w);
        if (answer != IDYES || n != serial) continue; /* it may have ended meanwhile */
        blame(id);
        app_log("closed because of %s", id);
        TerminateProcess(GetCurrentProcess(), 3);
    }
    return 0;
}

void guard_start(void) {
    static int started;
    if (started) return;
    started = 1;
    ui_thread = GetCurrentThreadId();
    crash_tell(on_crash);
    wchar_t *p = mark();
    size_t n;
    char key[128], s[256], *id = (char *)k_file_load(p, &n);
    if (id) {
        const Addon *a = n < 100 ? addons_find(id) : NULL;
        if (a && a->kind == ADDON_EXTENSION) {
            snprintf(key, sizeof(key), "off.%s", id);
            setting_set(key, "1");
            settings_save();
            ui_toast(tr_fill(s, sizeof(s), T(EXTENSION_BLAMED), a->name, NULL));
            app_log("extension %s: turned off, it did not let the app go on", id);
        }
        DeleteFileW(p);
    }
    k_free(id);
    k_free(p);
    HANDLE t = CreateThread(NULL, 64 << 10, watch, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
