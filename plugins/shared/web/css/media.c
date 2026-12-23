/* @media, @supports and @container conditions. */
#include "web/css/css.h"

typedef struct Cond {
    const CssTok *t;
    int n, i, depth;
    const WebView *v; /* NULL while evaluating @supports */
    const WebNode *box; /* @container: the element whose size and properties count */
} Cond;

enum { NO, YES, UNKNOWN }; /* unknown stays unknown when negated, and does not match */

static int length_px(const WebView *v, const CssTok *t, int n, float *out) {
    Style s = *css_initial_style();
    KArena a = {0};
    CssCtx cx = {&a, &s, &s, v, 16, 0, 0, 0, NULL, 0};
    CssLen l;
    int k = css_length(&cx, t, n, 0, &l);
    k_arena_free(&a);
    if (!k && t->type == T_NUMBER) l.v = t->num, l.pct = 0, k = 1;
    *out = k ? l.v : 0;
    return k;
}

static int compare(float have, char op, int eq, float want) {
    if (op == '<') return eq ? have <= want : have < want;
    if (op == '>') return eq ? have >= want : have > want;
    float d = have - want;
    return d < 0.01f && d > -0.01f;
}

/* Numeric features; keywords are handled apart. */
static int feature_value(const WebView *v, const char *name, float *out) {
    if (!k_stricmp(name, "width") || !k_stricmp(name, "device-width") || !k_stricmp(name, "inline-size")) *out = v->width;
    else if (!k_stricmp(name, "height") || !k_stricmp(name, "device-height") || !k_stricmp(name, "block-size")) *out = v->height;
    else if (!k_stricmp(name, "aspect-ratio") || !k_stricmp(name, "device-aspect-ratio")) *out = v->width / K_MAX(v->height, 1.0f);
    else if (!k_stricmp(name, "resolution") || !k_stricmp(name, "device-pixel-ratio")) *out = 1;
    else if (!k_stricmp(name, "color")) *out = 8;
    else if (!k_stricmp(name, "monochrome") || !k_stricmp(name, "color-index") || !k_stricmp(name, "grid")) *out = 0;
    else return 0;
    return 1;
}

static int keyword_feature(const WebView *v, const char *name, const char *val) {
    static const struct { const char *name, *val; } fixed[] = {
        {"hover", "hover"}, {"any-hover", "hover"}, {"pointer", "fine"}, {"any-pointer", "fine"}, {"scripting", "none"},
        {"prefers-reduced-motion", "reduce"}, {"update", "none"}, {"overflow-block", "scroll"}, {"color-gamut", "srgb"},
        {"prefers-contrast", "no-preference"}, {"forced-colors", "none"}, {"inverted-colors", "none"}, {"display-mode", "standalone"}};
    if (!k_stricmp(name, "prefers-color-scheme")) return !k_stricmp(val, v->dark ? "dark" : "light");
    if (!k_stricmp(name, "orientation")) return !k_stricmp(val, v->width > v->height ? "landscape" : "portrait");
    for (int i = 0; i < K_COUNT(fixed); i++)
        if (!k_stricmp(fixed[i].name, name)) return !k_stricmp(fixed[i].val, val);
    return UNKNOWN;
}

static int number_or_ratio(const Cond *c, const CssTok *t, int n, float *out) {
    if (n >= 3 && t[0].type == T_NUMBER && t[1].type == T_DELIM && t[1].ch == '/' && t[2].type == T_NUMBER && t[2].num) {
        *out = t[0].num / t[2].num;
        return 3;
    }
    if (n >= 1 && t->type == T_DIM && (t->unit == U_DPI || t->unit == U_DPPX || t->unit == U_DPCM)) {
        *out = t->unit == U_DPI ? t->num / 96 : t->unit == U_DPCM ? t->num * 2.54f / 96 : t->num;
        return 1;
    }
    return n >= 1 ? length_px(c->v, t, n, out) : 0;
}

/* style(--name: value) or style(--name) */
static int style_query(const Cond *c, const CssTok *t, int n) {
    if (n < 1 || t->type != T_IDENT || strncmp(t->s, "--", 2) || !c->box->style) return UNKNOWN;
    const CssVar *v = c->box->style->vars;
    while (v && strcmp(v->name, t->s)) v = v->next;
    if (n == 1) return v && v->n;
    if (t[1].type != T_COLON) return UNKNOWN;
    t += 2, n -= 2;
    if (!v || v->n != n) return NO;
    for (int i = 0; i < n; i++)
        if (v->v[i].type != t[i].type || v->v[i].num != t[i].num || v->v[i].unit != t[i].unit || v->v[i].ch != t[i].ch || strcmp(v->v[i].s, t[i].s))
            return NO;
    return YES;
}

/* What is inside "( ... )". */
static int feature(const Cond *c, const CssTok *t, int n) {
    float have, want;
    if (n < 1) return UNKNOWN;
    if (t[0].type == T_IDENT) {
        const char *name = t[0].s;
        if (n == 1) return feature_value(c->v, name, &have) ? have != 0 : keyword_feature(c->v, name, "none") == NO;
        if (t[1].type == T_COLON) {
            if (n < 3) return UNKNOWN;
            if (!k_strnicmp(name, "-webkit-", 8)) name += 8;
            char op = '=';
            if (!k_strnicmp(name, "min-", 4)) op = '>', name += 4;
            else if (!k_strnicmp(name, "max-", 4)) op = '<', name += 4;
            if (t[2].type == T_IDENT) return keyword_feature(c->v, name, t[2].s);
            if (!feature_value(c->v, name, &have) || !number_or_ratio(c, t + 2, n - 2, &want)) return UNKNOWN;
            return compare(have, op, 1, want);
        }
    }
    /* range syntax: (400px <= width < 900px) */
    int at = 0;
    while (at < n && !(t[at].type == T_IDENT && feature_value(c->v, t[at].s, &have))) at++;
    if (at == n) return UNKNOWN;
    int ok = 1, any = 0;
    if (at > 1) {
        int eq = t[at - 1].type == T_DELIM && t[at - 1].ch == '=' && t[at - 2].type == T_DELIM, o = at - 1 - eq;
        if (t[o].type != T_DELIM || !number_or_ratio(c, t, o, &want)) return UNKNOWN;
        ok &= compare(have, t[o].ch == '<' ? '>' : t[o].ch == '>' ? '<' : '=', eq, want);
        any = 1;
    }
    if (at + 2 < n) {
        int eq = t[at + 2].type == T_DELIM && t[at + 2].ch == '=';
        if (t[at + 1].type != T_DELIM || !number_or_ratio(c, t + at + 2 + eq, n - at - 2 - eq, &want)) return UNKNOWN;
        ok &= compare(have, t[at + 1].ch, eq, want);
        any = 1;
    }
    return any ? ok : UNKNOWN;
}

static int supports_decl(const CssTok *t, int n) {
    if (n < 3 || t[0].type != T_IDENT || t[1].type != T_COLON) return UNKNOWN;
    int id = css_prop_find(t[0].s);
    if (id < 0) return t[0].s[0] == '-' && t[0].s[1] == '-';
    if (id < CSS_SHORTHAND) return css_valid(id, t + 2, n - 2);
    KArena a = {0};
    CssDecl d[CSS_MAX_LONGHANDS];
    int ok = css_expand(id, &a, t + 2, n - 2, d) > 0;
    k_arena_free(&a);
    return ok;
}

static int condition(Cond *c);

static int in_parens(Cond *c) {
    if (c->i >= c->n || c->depth > 12) return UNKNOWN;
    const CssTok *t = &c->t[c->i];
    int e = css_skip(c->t, c->n, c->i), r;
    if (t->type != T_LPAREN && t->type != T_FUNC) {
        c->i++;
        return UNKNOWN;
    }
    Cond in = {t + 1, K_MAX(e - c->i - 2, 0), 0, c->depth + 1, c->v, c->box};
    c->i = e;
    if (t->type == T_FUNC) {
        CssSelList l;
        CssSelMode m = {0, REL_NONE, NULL, 0};
        KArena a = {0};
        if (c->box && css_func(t, "style")) return style_query(&in, in.t, in.n);
        if (c->v || !css_func(t, "selector")) return NO;
        r = css_parse_selectors(&a, in.t, in.n, &m, &l);
        k_arena_free(&a);
        return r;
    }
    if (in.n && (in.t[0].type == T_LPAREN || css_is(in.t, "not") || in.t[0].type == T_FUNC)) return condition(&in);
    return c->v ? feature(&in, in.t, in.n) : supports_decl(in.t, in.n);
}

static int condition(Cond *c) {
    if (c->i < c->n && css_is(&c->t[c->i], "not")) {
        c->i++;
        int r = in_parens(c);
        return r == UNKNOWN ? UNKNOWN : !r;
    }
    int r = in_parens(c);
    while (c->i < c->n && (css_is(&c->t[c->i], "and") || css_is(&c->t[c->i], "or"))) {
        int is_or = css_is(&c->t[c->i++], "or"), b = in_parens(c);
        r = is_or ? (r == YES || b == YES ? YES : r == UNKNOWN || b == UNKNOWN ? UNKNOWN : NO)
                  : (r == NO || b == NO ? NO : r == UNKNOWN || b == UNKNOWN ? UNKNOWN : YES);
    }
    return r;
}

static int query(const WebView *v, const CssTok *t, int n) {
    Cond c = {t, n, 0, 0, v, NULL};
    int negate = 0, r = YES;
    if (n < 1) return 1;
    if (css_is(t, "only") || (css_is(t, "not") && n > 1 && t[1].type == T_IDENT)) {
        negate = css_is(t, "not");
        c.i++;
    }
    if (c.i < n && t[c.i].type == T_IDENT && !css_is(&t[c.i], "not")) {
        /* unknown types such as amzn-kf8 simply do not match */
        r = css_is(&t[c.i], "all") || css_is(&t[c.i], v->page_height > 0 ? "print" : "screen");
        c.i++;
        while (c.i < n && css_is(&t[c.i], "and")) {
            c.i++;
            int b = c.i < n && css_is(&t[c.i], "not") ? condition(&c) : in_parens(&c);
            r = r == YES && b == YES;
        }
        if (c.i < n) return 0;
    } else {
        r = condition(&c);
    }
    return negate ? r == NO : r == YES;
}

int css_media_match(const CssMedia *m, const WebView *v) {
    for (; m; m = m->outer) {
        int any = m->n == 0;
        for (int i = 0; i < m->n && !any;) {
            int e = css_comma(m->t, m->n, i);
            any = query(v, m->t + i, e - i);
            i = e + 1;
        }
        if (!any) return 0;
    }
    return 1;
}

int css_supports(const CssTok *t, int n) {
    Cond c = {t, n, 0, 0, NULL, NULL};
    if (n > 1 && t[0].type == T_IDENT && t[1].type == T_COLON) return supports_decl(t, n) == YES; /* @import supports(a: b) */
    return condition(&c) == YES;
}

/* ---- containers ------------------------------------------------------------------- */

static int named(const Style *s, const char *name) {
    for (int i = 0; i < s->container_name.n; i++)
        if (!strcmp(((const char *const *)s->container_name.v)[i], name)) return 1;
    return !name;
}

static const WebNode *container(const WebNode *n, const char *name, int type) {
    for (n = n->parent; n; n = n->parent)
        if (n->style && n->style->container_type >= type && (!name || named(n->style, name))) return n;
    return NULL;
}

const float *css_container_of(const WebNode *n, const char *name, int both_axes) {
    const WebNode *c = container(n, name, both_axes ? CT_SIZE : CT_INLINE);
    return c ? c->container : NULL;
}

/* Until the first layout nothing is known about sizes, and they do not match. */
static int container_query(const CssTok *t, int n, const WebNode *node, const WebView *v) {
    const char *name = NULL;
    int size = 0, tall = 0;
    if (n && t->type == T_IDENT && !css_is(t, "not")) name = t->s, t++, n--;
    if (!n) return 1;
    for (int i = 0; i < n; i++) {
        if (css_func(&t[i], "style")) {
            i = css_skip(t, n, i) - 1;
            continue;
        }
        size |= t[i].type == T_LPAREN;
        if (t[i].type != T_IDENT) continue;
        const char *s = t[i].s;
        if (!k_strnicmp(s, "min-", 4) || !k_strnicmp(s, "max-", 4)) s += 4;
        tall |= !k_stricmp(s, "height") || !k_stricmp(s, "block-size") || !k_stricmp(s, "aspect-ratio") || !k_stricmp(s, "orientation");
    }
    const WebNode *c = container(node, name, tall ? CT_SIZE : size ? CT_INLINE : CT_NORMAL);
    WebView box = *v;
    if (!c || (size && !c->container)) return 0;
    if (size) box.width = c->container[0], box.height = c->container[1];
    Cond k = {t, n, 0, 0, &box, c};
    return condition(&k) == YES;
}

int css_container_match(const CssMedia *m, const WebNode *n, const WebView *v) {
    for (; m; m = m->outer) {
        int any = 0;
        for (int i = 0; i < m->n && !any;) {
            int e = css_comma(m->t, m->n, i);
            any = container_query(m->t + i, e - i, n, v);
            i = e + 1;
        }
        if (!any) return 0;
    }
    return 1;
}
