/* @counter-style and symbols(). */
#include "web/css/css.h"

static const char *const systems[] = {"symbolic", "cyclic", "numeric", "alphabetic", "additive", "fixed", "extends", NULL};

/* A string, an identifier or nothing (pictures are not accepted). */
static const char *symbol(const CssTok *t) { return t->type == T_STRING || t->type == T_IDENT ? t->s : NULL; }

static int bound(const CssTok *t, int none) {
    return t->type == T_NUMBER ? (int)K_CLAMP(t->num, -1e9f, 1e9f) : none;
}

/* "a" "b" ... or, with weights, 10 "X", 5 "V" ... */
static int read_symbols(KArena *a, const CssTok *t, int n, int weights, CssCounterStyle *c) {
    int k = 0;
    c->symbols = k_arena_alloc(a, (size_t)n * sizeof(*c->symbols) + 1);
    for (int i = 0; i < n; i++) {
        if (weights && t[i].type == T_COMMA) continue;
        int w = 0;
        const char *s = symbol(&t[i]);
        if (weights) {
            if (i + 1 >= n) return 0;
            if (!s) w = bound(&t[i], -1), s = symbol(&t[++i]);
            else w = bound(&t[++i], -1);
            if (w < 0) return 0;
        }
        if (!s) return 0;
        c->symbols[k].s = s;
        c->symbols[k++].weight = w;
    }
    c->nsymbols = k;
    return k > 0;
}

static void descriptor(KArena *a, const char *name, const CssTok *t, int n, CssCounterStyle *c) {
    const char *s = symbol(t);
    if (!k_stricmp(name, "system")) {
        int k = css_keyword(t, systems);
        if (k < 0) return;
        c->system = (u8)k;
        if (k == CS_FIXED && n > 1) c->first = bound(&t[1], 1);
        if (k == CS_EXTENDS && n > 1) c->extends = t[1].s;
    } else if (!k_stricmp(name, "symbols")) {
        read_symbols(a, t, n, 0, c);
    } else if (!k_stricmp(name, "additive-symbols")) {
        read_symbols(a, t, n, 1, c);
    } else if (!k_stricmp(name, "negative") && s) {
        c->negative[0] = s;
        c->negative[1] = n > 1 ? symbol(&t[1]) : NULL;
    } else if (!k_stricmp(name, "prefix") && s) {
        c->prefix = s;
    } else if (!k_stricmp(name, "suffix") && s) {
        c->suffix = s;
    } else if (!k_stricmp(name, "fallback") && t->type == T_IDENT) {
        c->fallback = s;
    } else if (!k_stricmp(name, "pad") && n == 2) {
        int at = t->type == T_NUMBER ? 0 : 1;
        c->pad_n = K_CLAMP(bound(&t[at], 0), 0, 60);
        c->pad = symbol(&t[!at]);
    } else if (!k_stricmp(name, "range") && !css_is(t, "auto")) {
        for (int i = 0; i < n && c->nranges < K_COUNT(c->range); i = css_comma(t, n, i) + 1) {
            if (i + 1 >= n) break;
            c->range[c->nranges].lo = bound(&t[i], -2147483647);
            c->range[c->nranges++].hi = bound(&t[i + 1], 2147483647);
        }
    }
}

static int complete(const CssCounterStyle *c) {
    return c->system == CS_EXTENDS ? c->extends != NULL : c->nsymbols >= (c->system == CS_NUMERIC || c->system == CS_ALPHABETIC ? 2 : 1);
}

int css_counter_style(KArena *a, const char *name, const CssTok *t, int n, CssCounterStyle *c) {
    memset(c, 0, sizeof(*c));
    c->name = name;
    c->first = 1;
    for (int i = 0, e; i < n; i = e + 1) {
        for (e = i; e < n && t[e].type != T_SEMI;) e = css_skip(t, n, e);
        if (e - i >= 3 && t[i].type == T_IDENT && t[i + 1].type == T_COLON) descriptor(a, t[i].s, t + i + 2, e - i - 2, c);
    }
    return complete(c);
}

int css_symbols(KArena *a, const CssTok *t, int n, CssCounterStyle *c) {
    memset(c, 0, sizeof(*c));
    c->first = 1;
    c->suffix = " ";
    int e = css_skip(t, n, 0), i = 1, k = css_keyword(&t[1], systems);
    if (k >= 0 && t[1].type == T_IDENT) c->system = (u8)k, i++;
    if (c->system == CS_ADDITIVE || c->system == CS_EXTENDS || !read_symbols(a, t + i, e - i - 1, 0, c) || !complete(c)) return 0;
    return e;
}