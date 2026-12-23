#include "core/theme.h"

#include "kit/io.h"

Theme theme;

static void defaults(Theme *t, int dark) {
    t->dark = dark;
#define X(name, d, l) t->name = dark ? d : l;
    THEME_COLORS(X)
#undef X
}

void theme_builtin(int dark) {
    memset(&theme, 0, sizeof(theme));
    defaults(&theme, dark);
}

/* "#RRGGBB" or "#RRGGBBAA", as in CSS */
static int color(const char *s, u32 *out) {
    u32 v = 0;
    int n = 0;
    if (!s || *s++ != '#') return 0;
    for (; *s; s++, n++) {
        int c = *s | 32;
        if (*s >= '0' && *s <= '9') v = v << 4 | (u32)(*s - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10);
        else return 0;
    }
    if (n == 6) *out = 0xFF000000u | v;
    else if (n == 8) *out = v << 24 | v >> 8;
    else return 0;
    return 1;
}

int theme_parse(Theme *out, const char *json, size_t n) {
    KArena a = {0};
    const KJson *j = k_json_parse(&a, json, n), *c = k_json_get(j, "colors");
    int ok = c != NULL;
    if (ok) {
        memset(out, 0, sizeof(*out));
        defaults(out, strcmp(k_json_str(j, "base", "dark"), "light") != 0);
#define X(name, d, l) color(k_json_str(c, #name, NULL), &out->name);
        THEME_COLORS(X)
#undef X
    }
    k_arena_free(&a);
    return ok;
}

int theme_load(const char *id, const wchar_t *file) {
    size_t n;
    u8 *d = k_file_load(file, &n);
    Theme t;
    int ok = d && theme_parse(&t, (char *)d, n);
    k_free(d);
    if (!ok) return 0;
    k_strlcpy(t.id, id, sizeof(t.id));
    theme = t;
    return 1;
}

int theme_color(const char *name, u32 *argb) {
#define X(n, d, l) \
    if (!strcmp(name, #n)) return *argb = theme.n, 1;
    THEME_COLORS(X)
#undef X
    return 0;
}
