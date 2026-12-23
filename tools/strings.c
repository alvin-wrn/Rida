/*
 * Keeps translations complete. Writes plugins/languages/en/strings.json from the
 * texts in the source, and tells what each other language lacks, has in excess,
 * or got wrong in its {0} {1} placeholders. Exit code 1 if anything is wrong.
 */
#include "../app/src/core/i18n.h"
#include "kit/io.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static const char *const table[][2] = {
#define X(id, en) {#id, en},
    STRINGS(X)
#undef X
};

static int same_holes(const char *a, const char *b) {
    return !strstr(a, "{0}") == !strstr(b, "{0}") && !strstr(a, "{1}") == !strstr(b, "{1}");
}

int main(void) {
    KBuf b = {0};
    int wrong = 0;
    k_buf_str(&b, "{\"strings\": {");
    for (int i = 0; i < K_COUNT(table); i++) {
        k_buf_str(&b, i ? ",\n  " : "\n  ");
        k_json_quote(&b, table[i][0]);
        k_buf_str(&b, ": ");
        k_json_quote(&b, table[i][1]);
    }
    k_buf_str(&b, "\n}}\n");
    if (!k_file_save(L"plugins/languages/en/strings.json", b.data, b.len)) return puts("cannot write"), 1;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(L"plugins/languages/*", &d);
    if (h == INVALID_HANDLE_VALUE) return 1;
    do {
        wchar_t p[400];
        size_t n;
        KArena a = {0};
        if (d.cFileName[0] == L'.' || !wcscmp(d.cFileName, L"en")) continue;
        swprintf(p, 400, L"plugins/languages/%ls/strings.json", d.cFileName);
        char *t = (char *)k_file_load(p, &n);
        const KJson *s = t ? k_json_get(k_json_parse(&a, t, n), "strings") : NULL;
        int found = 0;
        for (int i = 0; i < K_COUNT(table); i++) {
            const char *v = k_json_str(s, table[i][0], NULL);
            if (!v) printf("%ls: missing %s\n", d.cFileName, table[i][0]), wrong++;
            else if (found++, !same_holes(v, table[i][1])) printf("%ls: placeholders of %s\n", d.cFileName, table[i][0]), wrong++;
        }
        printf("%ls: %d of %d\n", d.cFileName, found, K_COUNT(table));
        if (s && s->count != found) printf("%ls: %d unknown keys\n", d.cFileName, s->count - found), wrong++;
        k_arena_free(&a);
        k_free(t);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return wrong != 0;
}
