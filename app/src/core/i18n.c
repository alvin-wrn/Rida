#include "core/i18n.h"

#include "kit/io.h"

static const struct { const char *key, *english; } table[STR_COUNT] = {
#define X(id, en) {#id, en},
    STRINGS(X)
#undef X
};

static const char *loaded[STR_COUNT];
static KArena arena;
static char language[32] = "en";

const char *tr(StringId id) { return loaded[id] ? loaded[id] : table[id].english; }
const char *i18n_language(void) { return language; }

void i18n_english(void) {
    memset(loaded, 0, sizeof(loaded));
    k_strlcpy(language, "en", sizeof(language));
    /* the arena stays: widgets may hold a string until the end of the frame */
}

int i18n_load(const char *id, const wchar_t *file) {
    size_t n;
    u8 *d = k_file_load(file, &n);
    const KJson *j = d ? k_json_parse(&arena, (char *)d, n) : NULL, *s = k_json_get(j, "strings");
    k_free(d);
    if (!s) return 0;
    for (int i = 0; i < STR_COUNT; i++) loaded[i] = k_json_str(s, table[i].key, NULL);
    k_strlcpy(language, id, sizeof(language));
    return 1;
}

const char *tr_fill(char *buf, size_t size, const char *t, const char *a0, const char *a1) {
    size_t n = 0;
    while (*t && n + 1 < size) {
        if (t[0] == '{' && (t[1] == '0' || t[1] == '1') && t[2] == '}') {
            const char *a = t[1] == '0' ? a0 : a1;
            k_strlcpy(buf + n, a ? a : "", size - n);
            n += strlen(buf + n);
            t += 3;
        } else {
            buf[n++] = *t++;
        }
    }
    buf[n] = 0;
    return buf;
}
