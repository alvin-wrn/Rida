#include "core/settings.h"

#include "core/log.h"
#include "core/paths.h"
#include "kit/io.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Pair { char *key, *value; } Pair;
static Pair *pairs;
static int count, cap, dirty;
static ULONGLONG changed_at;

static int find(const char *key) {
    for (int i = 0; i < count; i++)
        if (!strcmp(pairs[i].key, key)) return i;
    return -1;
}

void settings_load(void) {
    wchar_t *p = path_join(path_data_dir(), L"settings.json");
    size_t n;
    u8 *d = k_file_load(p, &n);
    KArena a = {0};
    const KJson *j = d ? k_json_parse(&a, (char *)d, n) : NULL;
    if (d && !j) {
        wchar_t *keep = path_join(path_data_dir(), L"settings.damaged.json");
        app_log("settings.json is damaged; it was kept as settings.damaged.json");
        MoveFileExW(p, keep, MOVEFILE_REPLACE_EXISTING);
        k_free(keep);
    }
    for (const KJson *c = j ? j->child : NULL; c; c = c->next)
        if (c->key && c->type == K_JSON_STRING) setting_set(c->key, c->str);
    k_arena_free(&a);
    k_free(d);
    k_free(p);
    dirty = 0;
}

void settings_save(void) {
    if (!dirty) return;
    KBuf b = {0};
    k_buf_str(&b, "{");
    for (int i = 0; i < count; i++) {
        k_buf_str(&b, i ? ",\n  " : "\n  ");
        k_json_quote(&b, pairs[i].key);
        k_buf_str(&b, ": ");
        k_json_quote(&b, pairs[i].value);
    }
    k_buf_str(&b, "\n}\n");
    wchar_t *p = path_join(path_data_dir(), L"settings.json");
    if (k_file_save(p, b.data, b.len)) dirty = 0;
    else app_log("settings.json could not be written");
    k_free(p);
    k_buf_free(&b);
}

void settings_save_later(void) {
    if (dirty && GetTickCount64() - changed_at > 1500) settings_save();
}

const char *setting(const char *key, const char *fallback) {
    int i = find(key);
    return i < 0 ? fallback : pairs[i].value;
}

double setting_num(const char *key, double fallback) {
    const char *s = setting(key, NULL), *e;
    if (!s) return fallback;
    double v = k_strtod(s, &e);
    return e == s ? fallback : v;
}

void setting_set(const char *key, const char *value) {
    int i = find(key);
    if (i >= 0 && value && !strcmp(pairs[i].value, value)) return;
    if (i < 0 && !value) return;
    char *copy = value ? k_strdup(value) : NULL; /* value may be the old one */
    if (i >= 0) {
        k_free(pairs[i].value);
        if (copy) {
            pairs[i].value = copy;
        } else {
            k_free(pairs[i].key);
            pairs[i] = pairs[--count];
        }
    } else {
        Pair p = {k_strdup(key), copy};
        K_PUSH(pairs, count, cap, p);
    }
    dirty = 1;
    changed_at = GetTickCount64();
}

void setting_set_num(const char *key, double v) {
    char s[48];
    snprintf(s, sizeof(s), "%.6g", v);
    setting_set(key, s);
}

void setting_each(const char *prefix, void (*fn)(const char *, const char *, void *), void *user) {
    size_t n = strlen(prefix);
    for (int i = 0; i < count; i++)
        if (!strncmp(pairs[i].key, prefix, n)) fn(pairs[i].key, pairs[i].value, user);
}
