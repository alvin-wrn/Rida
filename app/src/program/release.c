#include "program/release.h"

#include "kit/io.h"

#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static int is_version(const char *s, size_t n) {
    int digit = 0;
    if (!n) return 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] >= '0' && s[i] <= '9') digit = 1;
        else if (s[i] != '.' || !digit) return 0; /* no dot at the start, nor two together */
        else digit = 0;
    }
    return digit;
}

int release_parse(Release *r, const char *text, size_t n) {
    KArena a = {0};
    const KJson *j = k_json_parse(&a, text, n);
    const char *v = k_json_str(j, "version", ""), *u = k_json_str(j, "url", ""), *h = k_json_str(j, "sha256", "");
    memset(r, 0, sizeof(*r));
    int ok = is_version(v, strlen(v)) && strlen(v) < sizeof(r->version) && *u && strlen(u) < sizeof(r->url) && strlen(h) == 64 &&
             strspn(h, "0123456789abcdefABCDEF") == 64;
    if (ok) {
        k_strlcpy(r->version, v, sizeof(r->version));
        k_strlcpy(r->url, u, sizeof(r->url));
        k_strlcpy(r->sha256, h, sizeof(r->sha256));
    }
    k_arena_free(&a);
    return ok;
}

int release_is(const char *sha256, const void *data, size_t n) {
    char hex[65];
    k_sha256_hex(data, n, hex);
    return !k_stricmp(hex, sha256);
}

int release_is_file(const char *sha256, const wchar_t *path) {
    size_t n;
    u8 *d = k_file_load(path, &n);
    int same = d && release_is(sha256, d, n);
    k_free(d);
    return same;
}

static wchar_t *with(const wchar_t *path, const char *more) {
    wchar_t *m = k_utf8_to_wide(more);
    size_t a = wcslen(path), b = wcslen(m) + 1;
    wchar_t *p = k_alloc((a + b) * sizeof(wchar_t));
    memcpy(p, path, a * sizeof(wchar_t));
    memcpy(p + a, m, b * sizeof(wchar_t));
    k_free(m);
    return p;
}

int release_place(const wchar_t *exe, const char *version, const void *data, size_t n) {
    char more[48] = ".";
    k_strlcpy(more + 1, version, 40);
    k_strlcpy(more + strlen(more), ".old", 5);
    wchar_t *fresh = with(exe, ".new"), *old = with(exe, more);
    int ok = k_file_save(fresh, data, n);
    if (ok) {
        DeleteFileW(old);
        ok = MoveFileExW(exe, old, MOVEFILE_WRITE_THROUGH) != 0;
        if (ok && !MoveFileExW(fresh, exe, MOVEFILE_WRITE_THROUGH)) {
            MoveFileExW(old, exe, MOVEFILE_WRITE_THROUGH);
            ok = 0;
        }
        if (ok) SetFileAttributesW(old, FILE_ATTRIBUTE_HIDDEN); /* until it can be deleted */
        else DeleteFileW(fresh);
    }
    k_free(fresh);
    k_free(old);
    return ok;
}

void release_clean(const wchar_t *exe) {
    wchar_t *pattern = with(exe, ".*.old"), *fresh = with(exe, ".new");
    const wchar_t *slash = wcsrchr(exe, L'\\');
    size_t dir = slash ? (size_t)(slash - exe) + 1 : 0, name = wcslen(exe) - dir;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pattern, &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            /* only what was named here: "<exe>.1.2.3.old" */
            char *u = wcslen(d.cFileName) > name + 5 ? k_wide_to_utf8(d.cFileName + name + 1) : NULL;
            size_t n = u ? strlen(u) : 0;
            if (n > 4 && is_version(u, n - 4)) {
                wchar_t *p = k_alloc((dir + wcslen(d.cFileName) + 1) * sizeof(wchar_t));
                memcpy(p, exe, dir * sizeof(wchar_t));
                memcpy(p + dir, d.cFileName, (wcslen(d.cFileName) + 1) * sizeof(wchar_t));
                DeleteFileW(p); /* in use by another process: the next time */
                k_free(p);
            }
            k_free(u);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    DeleteFileW(fresh);
    k_free(fresh);
    k_free(pattern);
}
