/* Addresses inside a book, and character encodings. */
#include "web/web.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int web_url_external(const char *url) {
    const char *s = url;
    while ((*s | 32) >= 'a' && (*s | 32) <= 'z') s++;
    if (s == url) return 0;
    while (((*s | 32) >= 'a' && (*s | 32) <= 'z') || (*s >= '0' && *s <= '9') || *s == '+' || *s == '-' || *s == '.') s++;
    return *s == ':' && s - url > 1; /* "c:" would be a drive letter */
}

static int hex(int c) {
    return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

static void unescape(KBuf *b, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            int c = hex(s[i + 1]) << 4 | hex(s[i + 2]);
            k_buf_byte(b, (u8)(c ? c : ' '));
            i += 2;
        } else {
            k_buf_byte(b, (u8)(s[i] == '\\' ? '/' : s[i]));
        }
    }
}

char *web_url_resolve(const char *base, const char *ref) {
    while (*ref == ' ' || *ref == '\n' || *ref == '\t' || *ref == '\r') ref++;
    if (web_url_external(ref)) return k_strdup(ref);
    const char *frag = strchr(ref, '#');
    size_t path = strcspn(ref, "#?"), dir = strcspn(base, "#");
    KBuf b = {0}, out = {0};
    if (!path) {
        k_buf_append(&out, base, dir);
    } else {
        if (ref[0] != '/') {
            while (dir && base[dir - 1] != '/') dir--;
            k_buf_append(&b, base, dir);
        }
        unescape(&b, ref, path);
        /* remove "." and ".." segments */
        const char *s = k_buf_cstr(&b);
        while (*s) {
            size_t n = strcspn(s, "/");
            if (n == 2 && s[0] == '.' && s[1] == '.') {
                if (out.len) out.len--;
                while (out.len && out.data[out.len - 1] != '/') out.len--;
            } else if (n && !(n == 1 && s[0] == '.')) {
                k_buf_append(&out, s, n);
                if (s[n]) k_buf_byte(&out, '/');
            }
            s += n;
            if (*s) s++;
        }
    }
    if (frag) {
        k_buf_byte(&out, '#');
        unescape(&out, frag + 1, strlen(frag + 1));
    }
    k_buf_free(&b);
    return k_buf_cstr(&out);
}

/* ---- encodings -------------------------------------------------------------- */

static int find_encoding(const char *s, size_t n, char out[32]) {
    static const char *const keys[] = {"encoding=", "charset="};
    n = K_MIN(n, 1024u);
    for (int k = 0; k < 2; k++) {
        size_t len = strlen(keys[k]);
        for (size_t i = 0; i + len + 3 < n; i++) {
            if (k_strnicmp(s + i, keys[k], len)) continue;
            size_t q = i + len, m = 0;
            while (q < n && (s[q] == '"' || s[q] == '\'' || s[q] == ' ')) q++;
            while (q < n && m < 31 && s[q] != '"' && s[q] != '\'' && s[q] != ' ' && s[q] != ';' && s[q] != '>' && s[q] != '?') out[m++] = s[q++];
            out[m] = 0;
            return m > 0;
        }
    }
    return 0;
}

char *web_to_utf8(const u8 *d, size_t n, size_t *out_n) {
    static const struct { const char *name; UINT cp; } pages[] = {
        {"iso-8859-1", 1252}, {"latin1", 1252}, {"us-ascii", 1252}, {"windows-1252", 1252}, {"cp1252", 1252}, {"iso-8859-2", 28592},
        {"iso-8859-15", 28605}, {"windows-1250", 1250}, {"windows-1251", 1251}, {"windows-1253", 1253}, {"windows-1254", 1254},
        {"iso-8859-9", 1254}, {"koi8-r", 20866}, {"shift_jis", 932}, {"shift-jis", 932}, {"sjis", 932}, {"x-sjis", 932},
        {"windows-31j", 932}, {"euc-jp", 20932}, {"gb2312", 936}, {"gbk", 936}, {"gb18030", 54936}, {"big5", 950}, {"euc-kr", 949}};
    char *r = NULL, name[32];
    if (n >= 2 && ((d[0] == 0xFF && d[1] == 0xFE) || (d[0] == 0xFE && d[1] == 0xFF))) {
        r = k_utf16_to_utf8(d + 2, n - 2, d[0] == 0xFE);
    } else if (n >= 4 && ((d[0] == '<' && !d[1]) || (!d[0] && d[1] == '<'))) {
        r = k_utf16_to_utf8(d, n, !d[0]);
    } else if (!(n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) && find_encoding((const char *)d, n, name)) {
        for (int i = 0; i < K_COUNT(pages) && !r; i++) {
            if (k_stricmp(pages[i].name, name) || n > 0x3FFFFFFF) continue;
            int w = MultiByteToWideChar(pages[i].cp, 0, (const char *)d, (int)n, NULL, 0);
            wchar_t *wide = w > 0 ? k_try_alloc(((size_t)w + 1) * sizeof(wchar_t)) : NULL;
            if (!wide) return NULL;
            MultiByteToWideChar(pages[i].cp, 0, (const char *)d, (int)n, wide, w);
            r = k_utf16_to_utf8((const u8 *)wide, (size_t)w * 2, 0);
            k_free(wide);
        }
    }
    if (r) *out_n = strlen(r);
    return r;
}
