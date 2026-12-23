#include "platform/shell.h"

#include "kit/base.h"
#include "platform/window.h"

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

void show_in_folder(const wchar_t *file) {
    PIDLIST_ABSOLUTE id = ILCreateFromPathW(file);
    if (!id) return;
    SHOpenFolderAndSelectItems(id, 0, NULL, 0);
    ILFree(id);
}

int open_external(const char *uri) {
    if (k_strnicmp(uri, "http://", 7) && k_strnicmp(uri, "https://", 8) && k_strnicmp(uri, "mailto:", 7)) return 0;
    wchar_t *w = k_utf8_to_wide(uri);
    INT_PTR r = (INT_PTR)ShellExecuteW(window_handle(), L"open", w, NULL, NULL, SW_SHOWNORMAL);
    k_free(w);
    return r > 32;
}
