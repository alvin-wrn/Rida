#include "kit/base.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static void out_of_memory(void) {
    MessageBoxW(NULL, L"Out of memory.", L"R\x012B" L"d\x0101", MB_ICONERROR);
    ExitProcess(3);
}

void *k_alloc(size_t size) {
    void *p = calloc(1, size ? size : 1);
    if (!p) out_of_memory();
    return p;
}

void *k_realloc(void *old, size_t size) {
    void *p = realloc(old, size ? size : 1);
    if (!p) out_of_memory();
    return p;
}

void *k_try_alloc(size_t size) {
    if (size > 0x7fffffffu) return NULL;
    return calloc(1, size ? size : 1);
}

void k_free(void *p) { free(p); }

char *k_strndup(const char *s, size_t n) {
    char *p = k_alloc(n + 1);
    memcpy(p, s, n);
    return p;
}

char *k_strdup(const char *s) { return k_strndup(s, strlen(s)); }

/* ---- arena ------------------------------------------------------------- */

struct KArenaBlock {
    KArenaBlock *next;
    size_t used, cap;
    size_t pad; /* keeps the payload 16-byte aligned */
};

void *k_arena_alloc(KArena *a, size_t size) {
    size = (size + 15) & ~(size_t)15;
    KArenaBlock *b = a->head;
    if (!b || b->cap - b->used < size) {
        size_t cap = K_MAX(size, (size_t)32 * 1024);
        KArenaBlock *n = k_alloc(sizeof(*n) + cap);
        n->cap = cap;
        /* A dedicated large block goes behind the current one, which may still
         * have plenty of room for small requests. */
        if (b && size > 8 * 1024) {
            n->next = b->next;
            b->next = n;
        } else {
            n->next = b;
            a->head = n;
        }
        b = n;
        a->total += cap;
    }
    void *p = (u8 *)(b + 1) + b->used;
    b->used += size;
    return p;
}

char *k_arena_strndup(KArena *a, const char *s, size_t n) {
    char *p = k_arena_alloc(a, n + 1);
    memcpy(p, s, n);
    return p;
}

char *k_arena_strdup(KArena *a, const char *s) { return k_arena_strndup(a, s, strlen(s)); }

void k_arena_free(KArena *a) {
    for (KArenaBlock *b = a->head; b;) {
        KArenaBlock *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
    a->total = 0;
}

/* ---- buffer ------------------------------------------------------------ */

void k_buf_reserve(KBuf *b, size_t extra) {
    if (b->cap - b->len >= extra) return;
    size_t cap = b->cap ? b->cap * 2 : 256;
    while (cap - b->len < extra) cap *= 2;
    b->data = k_realloc(b->data, cap);
    b->cap = cap;
}

void k_buf_append(KBuf *b, const void *data, size_t n) {
    if (!n) return;
    k_buf_reserve(b, n);
    memcpy(b->data + b->len, data, n);
    b->len += n;
}

void k_buf_byte(KBuf *b, u8 v) {
    if (b->len == b->cap) k_buf_reserve(b, 1);
    b->data[b->len++] = v;
}

void k_buf_str(KBuf *b, const char *s) { k_buf_append(b, s, strlen(s)); }

void k_buf_fmt(KBuf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    k_buf_reserve(b, (size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf((char *)b->data + b->len, (size_t)n + 1, fmt, ap);
    va_end(ap);
    b->len += (size_t)n;
}

void k_buf_utf8(KBuf *b, u32 cp) {
    char t[4];
    k_buf_append(b, t, (size_t)k_utf8_put(t, cp));
}

char *k_buf_cstr(KBuf *b) {
    k_buf_reserve(b, 1);
    b->data[b->len] = 0;
    return (char *)b->data;
}

void k_buf_free(KBuf *b) {
    free(b->data);
    memset(b, 0, sizeof(*b));
}

/* ---- unicode ----------------------------------------------------------- */

u32 k_utf8_next(const char **ps, const char *end) {
    const u8 *s = (const u8 *)*ps;
    size_t left = end ? (size_t)(end - *ps) : 4;
    u32 c = s[0];
    if (c < 0x80) {
        *ps += 1;
        return c;
    }
    int n = c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : 0;
    if (!n || (size_t)n >= left + (end ? 0 : 1)) {
        *ps += 1;
        return 0xFFFD;
    }
    u32 cp = c & (0x3Fu >> n);
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *ps += i;
            return 0xFFFD;
        }
        cp = cp << 6 | (s[i] & 0x3F);
    }
    *ps += n + 1;
    static const u32 lowest[4] = {0, 0x80, 0x800, 0x10000};
    if (cp < lowest[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) return 0xFFFD;
    return cp;
}

int k_utf8_put(char out[4], u32 cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18);
    out[1] = (char)(0x80 | (cp >> 12 & 0x3F));
    out[2] = (char)(0x80 | (cp >> 6 & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

wchar_t *k_utf8_to_wide(const char *s) {
    size_t n = strlen(s), k = 0;
    wchar_t *w = k_alloc((n + 1) * sizeof(wchar_t));
    while (*s) {
        u32 cp = k_utf8_next(&s, NULL);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            w[k++] = (wchar_t)(0xD800 | cp >> 10);
            w[k++] = (wchar_t)(0xDC00 | (cp & 0x3FF));
        } else {
            w[k++] = (wchar_t)cp;
        }
    }
    return w;
}

char *k_wide_to_utf8(const wchar_t *s) {
    KBuf b = {0};
    for (; *s; s++) {
        u32 cp = (u16)*s;
        if (cp >= 0xD800 && cp < 0xDC00 && (u16)s[1] >= 0xDC00 && (u16)s[1] < 0xE000) {
            cp = 0x10000 + ((cp & 0x3FF) << 10) + ((u16)s[1] & 0x3FF);
            s++;
        }
        k_buf_utf8(&b, cp);
    }
    return k_buf_cstr(&b);
}

char *k_utf16_to_utf8(const u8 *d, size_t bytes, int be) {
    KBuf b = {0};
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        u32 cp = be ? k_be16(d + i) : k_le16(d + i);
        if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < bytes) {
            u32 lo = be ? k_be16(d + i + 2) : k_le16(d + i + 2);
            if (lo >= 0xDC00 && lo < 0xE000) {
                cp = 0x10000 + ((cp & 0x3FF) << 10) + (lo & 0x3FF);
                i += 2;
            }
        }
        if (cp) k_buf_utf8(&b, cp);
    }
    return k_buf_cstr(&b);
}

/* ---- ascii ------------------------------------------------------------- */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

int k_strnicmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++) {
        int d = lower((u8)*a) - lower((u8)*b);
        if (d || !*a) return d;
    }
    return 0;
}

int k_stricmp(const char *a, const char *b) { return k_strnicmp(a, b, (size_t)-1); }

int k_ends_with_i(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && k_stricmp(s + a - b, suffix) == 0;
}

double k_strtod(const char *s, const char **end) {
    const char *start = s;
    double sign = 1, v = 0;
    int digits = 0;
    if (*s == '+' || *s == '-') sign = *s++ == '-' ? -1 : 1;
    for (; *s >= '0' && *s <= '9'; s++, digits++) v = v * 10 + (*s - '0');
    if (*s == '.') {
        double f = 0.1;
        const char *dot = s++;
        for (; *s >= '0' && *s <= '9'; s++, digits++, f *= 0.1) v += (*s - '0') * f;
        if (s == dot + 1 && !digits) s = dot;
    }
    if (!digits) {
        if (end) *end = start;
        return 0;
    }
    if ((*s == 'e' || *s == 'E') &&
        ((s[1] >= '0' && s[1] <= '9') || ((s[1] == '-' || s[1] == '+') && s[2] >= '0' && s[2] <= '9'))) {
        int neg = s[1] == '-', e = 0;
        s += (s[1] == '-' || s[1] == '+') ? 2 : 1;
        for (; *s >= '0' && *s <= '9'; s++) e = e < 400 ? e * 10 + (*s - '0') : e;
        while (e-- > 0) v = neg ? v / 10 : v * 10;
    }
    if (end) *end = s;
    return sign * v;
}

void k_strlcpy(char *dst, const char *src, size_t size) {
    if (!size) return;
    size_t n = strlen(src);
    if (n >= size) {
        n = size - 1;
        /* never cut a UTF-8 sequence in half */
        while (n && ((u8)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

u64 k_hash(const void *data, size_t n, u64 seed) {
    const u8 *p = data;
    u64 h = seed ^ (0x9E3779B97F4A7C15ull + n);
    while (n >= 8) {
        u64 v;
        memcpy(&v, p, 8);
        h = (h ^ v) * 0xff51afd7ed558ccdull;
        h ^= h >> 32;
        p += 8;
        n -= 8;
    }
    u64 tail = 0;
    memcpy(&tail, p, n);
    h = (h ^ tail) * 0xc4ceb9fe1a85ec53ull;
    return h ^ h >> 29;
}
