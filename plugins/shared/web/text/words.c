/*
 * Words of the scripts that put no spaces between them: Thai, Lao, Khmer and
 * Burmese. It takes a dictionary, and Windows has one: the icu.dll that comes
 * with the system since 2017. Without it lines are cut at syllables, by rule.
 */
#include "web/text/text.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef void *(*OpenFn)(int type, const char *locale, const WCHAR *text, int32_t n, int *status);
typedef int32_t (*NextFn)(void *);
typedef void (*CloseFn)(void *);
static struct { OpenFn open; NextFn next; CloseFn close; } icu;
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK load(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o, (void)p, (void)c;
    HMODULE m = LoadLibraryExW(L"icu.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return TRUE;
    union { FARPROC p; OpenFn open; NextFn next; CloseFn close; } a, b, e;
    a.p = GetProcAddress(m, "ubrk_open");
    b.p = GetProcAddress(m, "ubrk_next");
    e.p = GetProcAddress(m, "ubrk_close");
    if (!a.p || !b.p || !e.p) return TRUE;
    icu.next = b.next;
    icu.close = e.close;
    icu.open = a.open;
    return TRUE;
}

int web_needs_words(u32 cp) {
    return (cp >= 0xE01 && cp <= 0xE4E) || (cp >= 0xE81 && cp <= 0xEDF && !(cp >= 0xED0 && cp <= 0xED9)) || (cp >= 0x1780 && cp <= 0x17D3) ||
           (cp >= 0x1000 && cp <= 0x103F) || (cp >= 0x1050 && cp <= 0x108F);
}

/* Starts of syllables that are safe to tell: a vowel written before its letter,
 * a letter after a vowel that closes, a letter that is not joined to the last. */
static void by_rule(const u32 *cp, int n, u8 *ok) {
    for (int i = 1; i < n; i++) {
        u32 c = cp[i], p = cp[i - 1], lao = c >= 0xE80 && c < 0xF00 ? 0x80 : 0;
        if (c < 0xF00) ok[i] = (c >= 0xE40 + lao && c <= 0xE44 + lao) || (p == 0xE30 + lao && !web_is_combining(c));
        else if (c < 0x10A0) ok[i] = c <= 0x102A && p != 0x1039 && !(i + 1 < n && (cp[i + 1] == 0x103A || cp[i + 1] == 0x1039));
        else ok[i] = c <= 0x17B3 && p != 0x17D2 && i + 1 < n && web_is_combining(cp[i + 1]);
    }
}

void web_words(const u32 *cp, int n, u8 *ok) {
    WCHAR text[512];
    InitOnceExecuteOnce(&once, load, NULL, NULL);
    memset(ok, 0, (size_t)n);
    for (int from = 0; from < n;) { /* all of these characters are in the first plane */
        int k = K_MIN(n - from, K_COUNT(text)), status = 0;
        for (int i = 0; i < k; i++) text[i] = (WCHAR)cp[from + i];
        void *b = icu.open ? icu.open(2 /* lines */, cp[from] < 0xE80 ? "th" : "", text, k, &status) : NULL;
        int cut = 0;
        if (b && status <= 0)
            for (int at = icu.next(b); at >= 0 && at < k; at = icu.next(b)) ok[from + at] = 1, cut = at;
        else by_rule(cp + from, k, ok + from);
        if (b) icu.close(b);
        from += from + k < n && cut ? cut : k;
    }
}