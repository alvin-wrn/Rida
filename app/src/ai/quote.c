#include "ai/quote.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static void push(Folded *f, u32 c, int at) {
    if (f->n == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 256;
        f->c = k_realloc(f->c, (size_t)f->cap * sizeof(u32));
        f->at = k_realloc(f->at, (size_t)f->cap * sizeof(int));
    }
    f->c[f->n] = c;
    f->at[f->n++] = at;
}

static int blank(u32 c) { return c <= ' ' || c == 0xA0 || c == 0xAD || (c >= 0x2000 && c <= 0x200B); } /* as pagetext_index */

static void fold(Folded *f, u32 c, int at) {
    static const char *const joined[] = {"ff", "fi", "fl", "ffi", "ffl", "st", "st"};
    if (c == '-' || (c >= 0x2010 && c <= 0x2015) || c == 0x2212) return;
    if (c >= 0xFB00 && c <= 0xFB06) {
        for (const char *p = joined[c - 0xFB00]; *p; p++) push(f, (u32)*p, at);
        return;
    }
    if (c == 0x2018 || c == 0x2019 || c == 0x201A || c == 0x2032 || c == 0xB4 || c == '`') c = '\'';
    if ((c >= 0x201C && c <= 0x201E) || c == 0x2033 || c == 0xAB || c == 0xBB) c = '"';
    if (c == 0x2026) {
        for (int i = 0; i < 3; i++) push(f, '.', at);
        return;
    }
    if (c < 0x10000) c = (u32)(uintptr_t)CharLowerW((LPWSTR)(uintptr_t)c) & 0xFFFF;
    push(f, c, at);
}

void folded_page(Folded *f, const PageText *t) {
    int at = 0;
    for (int i = 0; t && i < t->n; i++)
        for (const char *s = t->runs[i].s; *s;) {
            u32 c = k_utf8_next(&s, NULL);
            if (!blank(c)) fold(f, c, at++);
        }
}

void folded_text(Folded *f, const char *s) {
    int at = 0;
    while (*s) {
        u32 c = k_utf8_next(&s, NULL);
        if (!blank(c)) fold(f, c, at++);
    }
}

void folded_free(Folded *f) {
    k_free(f->c);
    k_free(f->at);
    memset(f, 0, sizeof(*f));
}

int folded_find(const Folded *in, const Folded *what, int from) {
    if (!what->n) return -1;
    for (int i = from; i + what->n <= in->n; i++)
        if (in->c[i] == what->c[0] && !memcmp(in->c + i, what->c, (size_t)what->n * sizeof(u32))) return i;
    return -1;
}

int quote_find(const PageText *t, const char *quote, const char *until, int which, int *a, int *b) {
    Folded page = {0}, q = {0}, u = {0};
    int times = 0, start = -1, end = -1;
    folded_page(&page, t);
    folded_text(&q, quote);
    folded_text(&u, until ? until : "");
    for (int i = folded_find(&page, &q, 0); i >= 0; i = folded_find(&page, &q, i + q.n))
        if (++times == which) start = i, end = i + q.n;
    if (start >= 0 && u.n) {
        int i = folded_find(&page, &u, start);
        end = i < 0 ? -1 : K_MAX(i + u.n, end);
    }
    if (end > 0) *a = page.at[start], *b = page.at[end - 1] + 1;
    folded_free(&page);
    folded_free(&q);
    folded_free(&u);
    return end > 0 ? times : 0;
}

void quote_copy(const PageText *t, int a, int b, KBuf *out) { pagetext_copy(t, pagetext_at(t, a, 0), pagetext_at(t, b, 1), out); }
