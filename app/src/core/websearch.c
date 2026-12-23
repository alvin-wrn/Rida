#include "core/websearch.h"

#include "core/settings.h"
#include "kit/base.h"
#include "kit/regex.h"
#include "platform/shell.h"

#include <stdio.h>
#include <stdlib.h>

#define MAX_TEXT 400 /* bytes; an address cannot be much longer */
#define SEPARATOR '\x1f'

static const WebEngine engines[] = {
    {"DuckDuckGo", "https://duckduckgo.com/?q=%s"},
    {"Google", "https://www.google.com/search?q=%s"},
    {"Bing", "https://www.bing.com/search?q=%s"},
    {"Brave", "https://search.brave.com/search?q=%s"},
    {"Startpage", "https://www.startpage.com/sp/search?query=%s"},
    {"Ecosia", "https://www.ecosia.org/search?q=%s"},
    {"Wikipedia", "https://www.wikipedia.org/w/index.php?search=%s"},
};

static WebRule rules[WEB_RULES];
static int nrules, loaded;

int web_engines(const WebEngine **v) {
    *v = engines;
    return K_COUNT(engines);
}

const char *web_engine(void) { return setting("web.engine", engines[0].url); }
void web_engine_set(const char *url) { setting_set("web.engine", url); }

int web_address_valid(const char *url) {
    int secure = !k_strnicmp(url, "https://", 8);
    const char *site = url + (secure ? 8 : 7);
    return (secure || !k_strnicmp(url, "http://", 7)) && *site && *site != '/' && *site != '%' && !strchr(url, ' ') && strstr(url, "%s");
}

void web_site_name(const char *url, char *out, int size) {
    for (int i = 0; i < K_COUNT(engines); i++)
        if (!strcmp(engines[i].url, url)) {
            k_strlcpy(out, engines[i].name, (size_t)size);
            return;
        }
    const char *s = strstr(url, "://");
    s = s ? s + 3 : url;
    if (!strncmp(s, "www.", 4)) s += 4;
    snprintf(out, (size_t)size, "%.*s", (int)strcspn(s, "/?"), s);
}

/* ---- rules ---- */

static void load_rule(const char *key, const char *value, void *user) {
    (void)user;
    int i = atoi(key + strlen("web.rule."));
    if (i < 0 || i >= WEB_RULES) return;
    WebRule *r = &rules[i];
    struct { char *to; size_t size; } part[4] = {{r->name, sizeof(r->name)}, {r->pattern, sizeof(r->pattern)}, {r->query, sizeof(r->query)}, {r->site, sizeof(r->site)}};
    r->automatic = *value == '1';
    for (int k = 0; k < 4 && (value = strchr(value, SEPARATOR)) != NULL; k++) {
        const char *end = strchr(++value, SEPARATOR);
        size_t n = end ? (size_t)(end - value) : strlen(value);
        n = K_MIN(n, part[k].size - 1);
        memcpy(part[k].to, value, n);
        part[k].to[n] = 0;
    }
    nrules = K_MAX(nrules, i + 1);
}

WebRule *web_rules(int *n) {
    if (!loaded) setting_each("web.rule.", load_rule, NULL);
    loaded = 1;
    *n = nrules;
    return rules;
}

void web_rules_changed(void) {
    for (int i = 0; i < WEB_RULES; i++) {
        char key[32];
        KBuf b = {0};
        const WebRule *r = &rules[i];
        snprintf(key, sizeof(key), "web.rule.%d", i);
        k_buf_fmt(&b, "%d\x1f%s\x1f%s\x1f%s\x1f%s", r->automatic, r->name, r->pattern, r->query, r->site);
        setting_set(key, i < nrules ? k_buf_cstr(&b) : NULL);
        k_buf_free(&b);
    }
}

WebRule *web_rule_add(void) {
    if (nrules == WEB_RULES) return NULL;
    memset(&rules[nrules], 0, sizeof(rules[0]));
    return &rules[nrules++];
}

void web_rule_remove(int i) {
    if (i < 0 || i >= nrules) return;
    memmove(&rules[i], &rules[i + 1], (size_t)(--nrules - i) * sizeof(rules[0]));
    web_rules_changed();
}

/* The last expressions compiled: they are asked about in every frame. */
static const KRegex *expression(const char *pattern) {
    static struct { char pattern[256]; KRegex *r; int used; } kept[WEB_RULES + 2];
    static int clock;
    int old = 0;
    for (int i = 0; i < K_COUNT(kept); i++) {
        if (kept[i].used && !strcmp(kept[i].pattern, pattern)) {
            kept[i].used = ++clock;
            return kept[i].r;
        }
        if (kept[i].used < kept[old].used) old = i;
    }
    k_regex_free(kept[old].r);
    k_strlcpy(kept[old].pattern, pattern, sizeof(kept[old].pattern));
    kept[old].used = ++clock;
    return kept[old].r = k_regex_new(pattern, 1);
}

int web_rule_valid(const WebRule *r) { return !r->pattern[0] || expression(r->pattern) != NULL; }

/* One line, without spaces around, and not longer than an address allows. */
static void tidy(const char *s, char out[MAX_TEXT + 1]) {
    int n = 0;
    while (*s) {
        const char *from = s;
        u32 c = k_utf8_next(&s, NULL);
        int space = c <= ' ' || c == 0xA0;
        if (space ? !n || out[n - 1] == ' ' : c == 0xAD) continue;
        if (n + (s - from) > MAX_TEXT) break;
        if (space) out[n++] = ' ';
        else while (from < s) out[n++] = *from++;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

char *web_question(const WebRule *r, const char *selected) {
    char text[MAX_TEXT + 1];
    int at[2 * K_REGEX_GROUPS];
    tidy(selected, text);
    if (!text[0]) return NULL;
    if (!r) return k_strdup(text);
    memset(at, -1, sizeof(at));
    if (r->pattern[0]) {
        const KRegex *re = expression(r->pattern);
        if (!re || !k_regex_find(re, text, at)) return NULL;
    } else {
        at[2] = 0, at[3] = (int)strlen(text);
    }
    at[0] = 0, at[1] = (int)strlen(text);
    KBuf b = {0};
    for (const char *p = r->query[0] ? r->query : "$1"; *p; p++) {
        if (p[0] == '$' && p[1] >= '0' && p[1] <= '9') {
            const int *g = &at[2 * (*++p - '0')];
            if (g[0] >= 0) k_buf_append(&b, text + g[0], (size_t)(g[1] - g[0]));
        } else {
            if (p[0] == '$' && p[1] == '$') p++;
            k_buf_byte(&b, (u8)*p);
        }
    }
    return k_buf_cstr(&b);
}

const WebRule *web_rule_for(const char *text) {
    int n;
    const WebRule *v = web_rules(&n);
    for (int i = 0; i < n; i++) {
        char *q = v[i].automatic ? web_question(&v[i], text) : NULL;
        int fits = q && *q;
        k_free(q);
        if (fits) return &v[i];
    }
    return NULL;
}

int web_open(const WebRule *r, const char *text) {
    const char *url = r && web_address_valid(r->site) ? r->site : web_engine();
    if (!web_address_valid(url)) url = engines[0].url;
    char *q = web_question(r, text);
    if (!q) return 0;
    const char *hole = strstr(url, "%s");
    KBuf u = {0};
    k_buf_append(&u, url, (size_t)(hole - url));
    for (const char *p = q; *p; p++) {
        if ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z') || strchr("-_.~", *p)) k_buf_byte(&u, (u8)*p);
        else k_buf_fmt(&u, "%%%02X", (u8)*p);
    }
    k_buf_str(&u, hole + 2);
    char *full = k_buf_cstr(&u);
    int ok = open_external(full);
    k_free(full);
    k_free(q);
    return ok;
}
