#include "core/i18n.h"

#include "core/log.h"
#include "kit/io.h"

static const char *const keys[STR_COUNT] = {
#define X(id, en) #id,
    STRINGS(X)
#undef X
};

static const char *loaded[STR_COUNT];
static char *spelled[STR_COUNT];
static KArena arena; /* never emptied: widgets may hold a string until the end of the frame */
static char language[32];
static int missing;

/* A language made for an older version lacks some texts. Until it is updated
 * the name of the text is shown: "TEXT_SIZE" as "Text size". */
static const char *spell(StringId id) {
    if (!spelled[id]) {
        char *s = spelled[id] = k_strdup(keys[id]);
        for (int i = 0; s[i]; i++) s[i] = s[i] == '_' ? ' ' : (char)(i ? s[i] | 32 : s[i]);
    }
    return spelled[id];
}

const char *tr(StringId id) { return loaded[id] ? loaded[id] : spell(id); }
const char *i18n_language(void) { return language; }
int i18n_missing(void) { return missing; }

int i18n_load(const char *id, const wchar_t *file) {
    size_t n;
    u8 *d = k_file_load(file, &n);
    const KJson *j = d ? k_json_parse(&arena, (char *)d, n) : NULL, *s = k_json_get(j, "strings");
    k_free(d);
    if (!s) return 0;
    missing = 0;
    for (int i = 0; i < STR_COUNT; i++) {
        loaded[i] = k_json_str(s, keys[i], NULL);
        missing += !loaded[i];
    }
    if (missing) app_log("language %s lacks %d texts", id, missing);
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
