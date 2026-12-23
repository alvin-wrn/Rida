#include "platform/shell.h"

#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "platform/window.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

void clipboard_set(const char *utf8) {
    wchar_t *w = k_utf8_to_wide(utf8);
    size_t n = wcslen(w), k = 0;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (n * 2 + 1) * sizeof(wchar_t));
    wchar_t *d = h ? GlobalLock(h) : NULL;
    if (d) {
        for (size_t i = 0; i < n; i++) { /* Windows programs expect CR LF */
            if (w[i] == L'\n' && (!i || w[i - 1] != L'\r')) d[k++] = L'\r';
            d[k++] = w[i];
        }
        d[k] = 0;
        GlobalUnlock(h);
        if (OpenClipboard(window_handle())) {
            EmptyClipboard();
            if (SetClipboardData(CF_UNICODETEXT, h)) h = NULL;
            CloseClipboard();
        }
    }
    if (h) GlobalFree(h);
    k_free(w);
}

char *clipboard_get(void) {
    char *s = NULL;
    if (OpenClipboard(window_handle())) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        const wchar_t *w = h ? GlobalLock(h) : NULL;
        if (w) {
            s = k_wide_to_utf8(w);
            GlobalUnlock(h);
        }
        CloseClipboard();
    }
    if (!s) return k_strdup("");
    char *o = s;
    for (const char *p = s; *p; p++)
        if (*p != '\r') *o++ = *p;
        else if (p[1] != '\n') *o++ = '\n';
    *o = 0;
    return s;
}

/* Asking Windows to open something answers messages while it waits: on the UI
 * thread the click being handled would be handled again. So, on a worker. */
static void folder_work(void *arg) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE id = ILCreateFromPathW(arg);
    if (id) SHOpenFolderAndSelectItems(id, 0, NULL, 0);
    ILFree(id);
    CoUninitialize();
    k_free(arg);
}

static void open_work(void *arg) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INT_PTR r = (INT_PTR)ShellExecuteW(NULL, L"open", arg, NULL, NULL, SW_SHOWNORMAL);
    app_log("opened a link outside: %s", r > 32 ? "ok" : "failed");
    CoUninitialize();
    k_free(arg);
}

void show_in_folder(const wchar_t *file) { job_run(JOB_NOW, folder_work, NULL, path_dup(file)); }

int open_external(const char *uri) {
    if (k_strnicmp(uri, "http://", 7) && k_strnicmp(uri, "https://", 8) && k_strnicmp(uri, "mailto:", 7)) return 0;
    job_run(JOB_NOW, open_work, NULL, k_utf8_to_wide(uri));
    return 1;
}
