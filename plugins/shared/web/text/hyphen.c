/*
 * Liang's hyphenation: patterns with a number between letters, the largest one
 * wins, odd means the word may be cut there.
 *
 * Languages that are cut by plain rules (Spanish, Portuguese, Italian, French,
 * Latin...) get their patterns made here from a line of letters. For others,
 * English and German among them, the patterns are tens of kilobytes of data with
 * their own licences: they are read from "hyphen\<language>.txt" next to the
 * plugin when somebody puts it there, in the format of TeX.
 */
#include "web/text/text.h"
#include "kit/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Pattern { u64 hash; u32 at; u8 len; } Pattern;
typedef struct Language {
    struct Language *next;
    char code[12];
    Pattern *slot;
    u32 nslots, used;
    KBuf points;
    int longest, left, right;
} Language;

static SRWLOCK lock = SRWLOCK_INIT;
static Language *languages; /* never freed: like the fonts, they serve every document */

static u64 mix(u64 h, u32 c) { return (h ^ c) * 0x100000001B3ull; }

static void insert(Language *l, const u32 *s, const u8 *points, int n) {
    u64 h = 0xCBF29CE484222325ull;
    for (int i = 0; i < n; i++) h = mix(h, s[i]);
    if (l->used * 2 >= l->nslots) {
        Pattern *old = l->slot;
        u32 count = l->nslots;
        l->nslots = K_MAX(count * 2, 1024);
        l->slot = k_alloc(l->nslots * sizeof(*l->slot));
        for (u32 i = 0; i < count; i++) {
            if (!old[i].len) continue;
            u32 k = (u32)(old[i].hash % l->nslots);
            while (l->slot[k].len) k = (k + 1) % l->nslots;
            l->slot[k] = old[i];
        }
        k_free(old);
    }
    u32 k = (u32)(h % l->nslots);
    while (l->slot[k].len && l->slot[k].hash != h) k = (k + 1) % l->nslots;
    if (l->slot[k].len) return;
    Pattern p = {h, (u32)l->points.len, (u8)n};
    k_buf_append(&l->points, points, (size_t)n + 1);
    l->slot[k] = p;
    l->used++;
    l->longest = K_MAX(l->longest, n);
}

/* TeX's format, words with their hyphens written included. */
static void read_patterns(Language *l, const char *s, size_t size) {
    const char *end = s + size;
    while (s < end) {
        u32 v[40];
        u8 p[41] = {0};
        int n = 0, word = 0, ok = 1;
        if (*s == '%') {
            while (s < end && *s != '\n') s++;
            continue;
        }
        if ((u8)*s <= ' ' || *s == '{' || *s == '}') {
            s++;
            continue;
        }
        const char *e = s;
        while (e < end && (u8)*e > ' ' && *e != '{' && *e != '}' && *e != '%') word |= *e++ == '-';
        if (word) v[n++] = '.';
        while (s < e) {
            u32 c = k_utf8_next(&s, e);
            if (c == '\\') ok = 0;
            else if (c >= '0' && c <= '9') p[n] = (u8)(c - '0');
            else if (word && c == '-') p[n] = 9;
            else if (n < 38) v[n] = web_lower(c), n++, p[n] = word ? 8 : 0;
            else ok = 0;
        }
        if (word) v[n++] = '.', p[n] = 0;
        if (ok && n) insert(l, v, p, n);
    }
}

/* Letters: the consonants; those of `joined` go together to the next syllable,
 * and so does an s before a consonant when `open_s`. */
static const struct { char code[4]; const char *joined; u8 open_s, left, right; } ruled[] = {
    {"es", "bl br cl cr dr fl fr gl gr pl pr tr ch ll rr kl kr tl", 0, 2, 2},
    {"gl", "bl br cl cr dr fl fr gl gr pl pr tr ch ll rr nh", 0, 2, 2},
    {"pt", "bl br cl cr dr fl fr gl gr pl pr tr vr ch lh nh", 0, 2, 2},
    {"it", "bl br cl cr dr fl fr gl gr pl pr tr vr ch gh gn sc ph th", 1, 2, 2},
    {"la", "bl br cl cr dr fl fr gl gr pl pr tr ch ph th gn", 0, 2, 2},
    {"fr", "bl br cl cr dr fl fr gl gr pl pr tr vr ch ph th gn", 0, 2, 3},
    {"eu", "bl br dr fl fr gl gr kl kr pl pr tr ll rr ts tx tz dd tt", 0, 2, 2},
    {"tr", "", 0, 2, 2}};

static void by_rule(Language *l, int k) {
    static const u32 letters[] = {'b', 'c', 'd', 'f', 'g', 'h', 'j', 'k', 'l', 'm', 'n', 'p', 'q', 'r', 's', 't', 'v', 'w', 'x', 'z',
                                  0xE7, 0xF1, 0x11F, 0x15F};
    for (int i = 0; i < K_COUNT(letters); i++) {
        u32 one[3] = {letters[i], 0, 0}, last[3] = {letters[i], '.', 0};
        static const u8 before[2] = {1, 0}, never[3] = {4, 0, 0};
        insert(l, one, before, 1);
        insert(l, last, never, 2);
        for (int j = 0; j < K_COUNT(letters); j++) {
            u32 two[3] = {letters[i], letters[j], '.'};
            int joined = ruled[k].open_s && letters[i] == 's' && letters[j] != 's';
            for (const char *s = ruled[k].joined; *s && !joined; s += s[2] ? 3 : 2) joined = (u8)s[0] == letters[i] && (u8)s[1] == letters[j];
            u8 apart[3] = {2, 0, 0}, along[3] = {0, 2, 0}, end[4] = {4, 4, 0, 0};
            insert(l, two, joined ? along : apart, 2);
            insert(l, two, end, 3);
        }
    }
    l->left = ruled[k].left;
    l->right = ruled[k].right;
}

static int from_file(Language *l) {
    HMODULE m;
    wchar_t path[MAX_PATH + 40];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)&languages, &m))
        return 0;
    DWORD n = GetModuleFileNameW(m, path, MAX_PATH);
    while (n && path[n - 1] != L'\\') n--;
    if (!n || n >= MAX_PATH) return 0;
    wcscpy(path + n, L"hyphen\\");
    n += 7;
    for (const char *s = l->code; *s; s++) path[n++] = (wchar_t)*s;
    wcscpy(path + n, L".txt");
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return 0;
    size_t size = 0;
    u8 *data = k_file_load(path, &size);
    if (!data) return 0;
    read_patterns(l, (char *)data, size);
    k_free(data);
    return l->used > 0;
}

static Language *add_language(const char *code) {
    Language *l = k_alloc(sizeof(*l));
    k_strlcpy(l->code, code, sizeof(l->code));
    l->left = 2;
    l->right = 3;
    l->next = languages;
    return languages = l;
}

void web_hyphen_patterns(const char *code, const char *text, size_t n) {
    AcquireSRWLockExclusive(&lock);
    read_patterns(add_language(code), text, n);
    ReleaseSRWLockExclusive(&lock);
}

static const Language *language(const char *lang) {
    char code[12];
    int n = 0;
    for (; lang[n] && n < 11 && ((lang[n] | 32) >= 'a' && (lang[n] | 32) <= 'z'); n++) code[n] = (char)(lang[n] | 32);
    code[n] = 0;
    if (!n) return NULL;
    AcquireSRWLockExclusive(&lock);
    Language *l = languages;
    while (l && strcmp(l->code, code)) l = l->next;
    if (!l) {
        l = add_language(code);
        int k = K_COUNT(ruled);
        if (!from_file(l))
            while (k-- > 0)
                if (!strcmp(ruled[k].code, code)) by_rule(l, k);
    }
    ReleaseSRWLockExclusive(&lock);
    return l->used ? l : NULL;
}

u64 web_hyphens(const char *lang, const u32 *word, int n) {
    if (!lang || n < 4 || n > 62) return 0;
    const Language *l = language(lang);
    if (!l) return 0;
    u32 s[64];
    u8 best[66] = {0};
    s[0] = s[n + 1] = '.';
    memcpy(s + 1, word, (size_t)n * sizeof(u32));
    for (int i = 0; i < n + 2; i++) {
        u64 h = 0xCBF29CE484222325ull;
        for (int k = i; k < n + 2 && k - i < l->longest; k++) {
            h = mix(h, s[k]);
            for (u32 q = (u32)(h % l->nslots); l->slot[q].len; q = (q + 1) % l->nslots) {
                if (l->slot[q].hash != h || l->slot[q].len != k - i + 1) continue;
                const u8 *p = l->points.data + l->slot[q].at;
                for (int j = 0; j <= k - i + 1; j++) best[i + j] = K_MAX(best[i + j], p[j]);
                break;
            }
        }
    }
    u64 out = 0;
    for (int i = l->left; i <= n - l->right; i++)
        if (best[i + 1] & 1) out |= 1ull << i;
    return out;
}