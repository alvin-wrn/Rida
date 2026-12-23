/* From text to rules. What is not understood is skipped as the grammar says. */
#include "web/css/css.h"

typedef struct Sheet {
    CssSheet *s;
    KArena *a;
    const CssTok *t;
    int n;
} Sheet;

/* Where the text being read is: the at-rules and the rule around it. */
typedef struct Place {
    CssWhere at;
    const CssWhere *kept;     /* copy of `at` for the rules, once one needs it */
    const CssSelList *parent; /* selectors of the rule around, or NULL */
    int depth;
} Place;

/* ---- declarations --------------------------------------------------------- */

typedef struct Decls {
    CssDecl *v;
    int n, cap;
} Decls;

static int uses_var(const CssTok *t, int n) {
    for (int i = 0; i < n; i++)
        if (css_func(&t[i], "var")) return 1;
    return 0;
}

static int is_wide(const CssTok *t, int n) {
    static const char *const wide[] = {"inherit", "initial", "unset", "revert", "revert-layer", NULL};
    return n == 1 && css_keyword(t, wide) >= 0;
}

static void declaration(KArena *a, const CssTok *t, int n, Decls *out) {
    if (n < 2 || t[0].type != T_IDENT || t[1].type != T_COLON) return;
    CssDecl d;
    memset(&d, 0, sizeof(d));
    d.v = t + 2;
    d.n = n - 2;
    if (d.n >= 2 && css_is(&d.v[d.n - 1], "important") && d.v[d.n - 2].type == T_DELIM && d.v[d.n - 2].ch == '!') {
        d.important = 1;
        d.n -= 2;
    }
    if (t[0].s[0] == '-' && t[0].s[1] == '-') {
        d.prop = CSS_CUSTOM;
        d.name = t[0].s;
        d.has_var = (u8)uses_var(d.v, d.n);
        K_PUSH(out->v, out->n, out->cap, d);
        return;
    }
    if (css_is(&t[0], "all")) {
        d.prop = CSS_ALL;
        if (is_wide(d.v, d.n)) K_PUSH(out->v, out->n, out->cap, d);
        return;
    }
    int id = css_prop_find(t[0].s);
    if (id < 0 || d.n < 1) return;
    d.prop = (u16)id;
    d.has_var = (u8)uses_var(d.v, d.n);
    if (d.has_var || (id < CSS_SHORTHAND && is_wide(d.v, d.n))) {
        K_PUSH(out->v, out->n, out->cap, d);
        return;
    }
    if (id < CSS_SHORTHAND) {
        if (css_valid(id, d.v, d.n)) K_PUSH(out->v, out->n, out->cap, d);
        return;
    }
    CssDecl part[CSS_MAX_LONGHANDS];
    int k = css_expand(id, a, d.v, d.n, part);
    for (int i = 0; i < k; i++) {
        part[i].important = d.important;
        K_PUSH(out->v, out->n, out->cap, part[i]);
    }
}

/* Moves what was gathered to a block; the list is left empty. */
static CssBlock *close_block(KArena *a, Decls *d) {
    CssBlock *b = k_arena_alloc(a, sizeof(*b));
    b->v = k_arena_alloc(a, (size_t)d->n * sizeof(*d->v) + 1);
    if (d->n) memcpy(b->v, d->v, (size_t)d->n * sizeof(*d->v));
    b->n = d->n;
    d->n = 0;
    return b;
}

CssBlock *css_block_parse(KArena *a, const char *text, size_t n, const char *base) {
    int k;
    CssTok *t = css_tokenize(a, text, n, base, &k);
    Decls d = {NULL, 0, 0};
    for (int i = 0; i < k;) {
        int e = i;
        while (e < k && t[e].type != T_SEMI) e = css_skip(t, k, e);
        declaration(a, t + i, e - i, &d);
        i = e + 1;
    }
    CssBlock *b = close_block(a, &d);
    k_free(d.v);
    return b;
}

/* ---- @font-face -------------------------------------------------------------- */

static u32 hex_until(const char **s, u32 fill) {
    u32 v = 0;
    for (;; (*s)++) {
        int c = **s | 32;
        if (**s >= '0' && **s <= '9') v = v << 4 | (u32)(**s - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10);
        else if (**s == '?') v = v << 4 | fill;
        else return v;
    }
}

static void unicode_ranges(KArena *a, const CssTok *t, int n, CssFontFace *f) {
    CssUnicodeRange *v = k_arena_alloc(a, (size_t)n * sizeof(*v));
    int nv = 0;
    for (int i = 0; i < n; i++) {
        const char *s = t[i].s, *q;
        if (t[i].type != T_IDENT || (s[0] | 32) != 'u' || s[1] != '+') continue;
        q = s += 2;
        v[nv].lo = hex_until(&s, 0);
        v[nv].hi = hex_until(&q, 15);
        if (*s == '-') s++, v[nv].hi = hex_until(&s, 15);
        if (v[nv].hi >= v[nv].lo) nv++;
    }
    f->ranges = v;
    f->nranges = nv;
}
static void font_face(Sheet *p, const CssTok *t, int n) {
    CssFontFace f;
    memset(&f, 0, sizeof(f));
    f.weight_lo = f.weight_hi = 400;
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && t[e].type != T_SEMI) e = css_skip(t, n, e);
        if (e - i >= 3 && t[i].type == T_IDENT && t[i + 1].type == T_COLON) {
            const CssTok *v = t + i + 2;
            int k = e - i - 2;
            if (css_is(&t[i], "font-family")) {
                if (v->type == T_STRING) f.family = v->s;
                else {
                    KBuf b = {0};
                    for (int j = 0; j < k && v[j].type == T_IDENT; j++) {
                        if (j) k_buf_byte(&b, ' ');
                        k_buf_str(&b, v[j].s);
                    }
                    f.family = k_arena_strdup(p->a, k_buf_cstr(&b));
                    k_buf_free(&b);
                }
            } else if (css_is(&t[i], "font-weight")) {
                if (v->type == T_NUMBER) f.weight_lo = f.weight_hi = (int)v->num;
                else if (css_is(v, "bold")) f.weight_lo = f.weight_hi = 700;
                if (k > 1 && v[1].type == T_NUMBER) f.weight_hi = (int)v[1].num;
            } else if (css_is(&t[i], "font-style")) {
                f.italic = css_is(v, "italic") || css_is(v, "oblique");
            } else if (css_is(&t[i], "unicode-range")) {
                unicode_ranges(p->a, v, k, &f);
            } else if (css_is(&t[i], "src")) {
                f.src = k_arena_alloc(p->a, (size_t)k * sizeof(*f.src));
                for (int j = 0; j < k; j++) {
                    if (v[j].type == T_URL) f.src[f.nsrc++].name = v[j].s;
                    if (!css_func(&v[j], "local")) continue;
                    KBuf b = {0};
                    for (j++; j < k && v[j].type != T_RPAREN; j++) {
                        if (b.len) k_buf_byte(&b, ' ');
                        k_buf_str(&b, v[j].s);
                    }
                    f.src[f.nsrc].local = 1;
                    f.src[f.nsrc++].name = k_arena_strdup(p->a, k_buf_cstr(&b));
                    k_buf_free(&b);
                }
            }
        }
        i = e + 1;
    }
    if (f.family && f.family[0] && f.nsrc) K_PUSH(p->s->faces, p->s->nfaces, p->s->cfaces, f);
}

/* ---- rules ----------------------------------------------------------------------- */

static void contents(Sheet *p, const CssTok *t, int n, Place *w);

static const CssMedia *condition(Sheet *p, const CssTok *t, int n, const CssMedia *outer) {
    CssMedia *m = k_arena_alloc(p->a, sizeof(*m));
    m->t = t;
    m->n = n;
    m->outer = outer;
    return m;
}

/* The layer called t[0].t[1]... inside `outer`; n = 0 makes an anonymous one. */
static const CssLayer *layer(Sheet *p, const CssTok *t, int n, const CssLayer *outer, const CssMedia *media) {
    CssSheet *s = p->s;
    int i = 0;
    do {
        const char *name = n && t[i].type == T_IDENT ? t[i].s : NULL;
        const CssLayer *l = NULL;
        for (int k = 0; k < s->nlayers && name && !l; k++)
            if (s->layers[k]->outer == outer && s->layers[k]->name && !strcmp(s->layers[k]->name, name)) l = s->layers[k];
        if (!l) {
            if (s->nlayers >= CSS_MAX_LAYERS) return outer;
            CssLayer *made = k_arena_alloc(p->a, sizeof(*made));
            made->name = name;
            made->outer = outer;
            made->media = media;
            made->id = s->nlayers;
            l = made;
            K_PUSH(s->layers, s->nlayers, s->clayers, l);
        }
        outer = l;
        i += 2; /* the name and the dot */
    } while (i < n);
    return outer;
}

/* @scope (root) to (limit) */
static const CssScope *scope(Sheet *p, const CssTok *t, int n, const Place *w) {
    CssScope *s = k_arena_alloc(p->a, sizeof(*s));
    CssSelMode m = {0, w->parent ? REL_NESTED : REL_SCOPE, w->parent, 0};
    int i = 0, e;
    s->outer = w->at.scope;
    if (i < n && t[i].type == T_LPAREN) {
        e = css_skip(t, n, i);
        if (!css_parse_selectors(p->a, t + 1, e - 2, &m, &s->root)) return NULL;
        i = e;
    } else if (w->parent) {
        s->root = *w->parent;
    }
    if (i + 1 < n && css_is(&t[i], "to") && t[i + 1].type == T_LPAREN) {
        e = css_skip(t, n, i + 1);
        m.parent = NULL;
        m.relative = REL_SCOPE;
        if (!css_parse_selectors(p->a, t + i + 2, e - i - 3, &m, &s->limit)) return NULL;
    }
    return s;
}

static void import(Sheet *p, const CssTok *in, int n, const Place *w) {
    CssImport im = {in->s, w->at.media, NULL, 0};
    int i = 1, use = 1;
    im.nlayers = p->s->nlayers;
    for (; i < n; i = css_skip(in, n, i)) {
        int e = css_skip(in, n, i);
        if (css_is(&in[i], "layer")) im.layer = layer(p, NULL, 0, NULL, w->at.media);
        else if (css_func(&in[i], "layer")) im.layer = layer(p, in + i + 1, e - i - 2, NULL, w->at.media);
        else if (css_func(&in[i], "supports")) use = css_supports(in + i + 1, e - i - 2) || css_supports(in + i, e - i);
        else break;
    }
    if (i < n) im.media = condition(p, in + i, n - i, w->at.media);
    if (use) K_PUSH(p->s->imports, p->s->nimports, p->s->cimports, im);
}

static void at_rule(Sheet *p, const CssTok *t, int prelude, int body, int body_n, const Place *w) {
    const CssTok *in = t + 1, *b = t + body;
    const char *name = t[0].s;
    int n = prelude - 1;
    Place q = *w;
    q.kept = NULL;
    q.depth++;
    if (!k_stricmp(name, "import")) {
        if (n >= 1 && (in->type == T_URL || in->type == T_STRING)) import(p, in, n, w);
    } else if (!k_stricmp(name, "layer")) {
        if (body < 0) {
            for (int i = 0, e; i < n; i = e + 1) e = css_comma(in, n, i), layer(p, in + i, e - i, w->at.layer, w->at.media);
            return;
        }
        q.at.layer = layer(p, in, n, w->at.layer, w->at.media);
        contents(p, b, body_n, &q);
    } else if (body < 0) {
        return;
    } else if (!k_stricmp(name, "media")) {
        q.at.media = condition(p, in, n, w->at.media);
        contents(p, b, body_n, &q);
    } else if (!k_stricmp(name, "container")) {
        q.at.container = condition(p, in, n, w->at.container);
        contents(p, b, body_n, &q);
    } else if (!k_stricmp(name, "supports")) {
        if (css_supports(in, n)) contents(p, b, body_n, &q);
    } else if (!k_stricmp(name, "scope")) {
        q.at.scope = scope(p, in, n, w);
        q.parent = NULL;
        if (q.at.scope) contents(p, b, body_n, &q);
    } else if (!k_stricmp(name, "document") || !k_stricmp(name, "starting-style")) {
        if (k_stricmp(name, "starting-style")) contents(p, b, body_n, &q);
    } else if (!k_stricmp(name, "font-face")) {
        font_face(p, b, body_n);
    } else if (!k_stricmp(name, "counter-style") && n == 1 && in->type == T_IDENT) {
        CssCounterStyle c;
        if (css_counter_style(p->a, in->s, b, body_n, &c)) K_PUSH(p->s->counters, p->s->ncounters, p->s->ccounters, c);
    }
}

/* What was declared so far becomes a rule for each selector around it. */
static void flush(Sheet *p, Decls *d, Place *w) {
    if (!d->n) return;
    CssBlock *b = close_block(p->a, d);
    if (!w->parent) return;
    if (!w->kept) w->kept = memcpy(k_arena_alloc(p->a, sizeof(w->at)), &w->at, sizeof(w->at));
    for (int k = 0; k < w->parent->n; k++) {
        if (w->parent->v[k].pseudo == PSEUDO_IGNORED) continue;
        CssRule r = {&w->parent->v[k], b, w->kept};
        K_PUSH(p->s->rules, p->s->nrules, p->s->crules, r);
    }
}

/* Rules and, inside a rule, declarations: anything that reaches a ';' before a '{'. */
static void contents(Sheet *p, const CssTok *t, int n, Place *w) {
    Decls d = {NULL, 0, 0};
    if (w->depth > 12) return;
    for (int i = 0; i < n;) {
        if (t[i].type == T_SEMI || t[i].type == T_RBRACE) {
            i++;
            continue;
        }
        int at = t[i].type == T_AT, e = i, ends = at || w->parent != NULL;
        int custom = w->parent && t[i].type == T_IDENT && !strncmp(t[i].s, "--", 2);
        while (e < n && (t[e].type != T_LBRACE || custom) && !(ends && t[e].type == T_SEMI)) {
            if (t[e].type == T_RBRACE) break; /* stray brace: drop what came before */
            e = css_skip(t, n, e);
        }
        if (e >= n || t[e].type != T_LBRACE) {
            if (at) at_rule(p, t + i, e - i, -1, 0, w);
            else if (w->parent) declaration(p->a, t + i, e - i, &d);
            i = e + 1;
            continue;
        }
        int close = css_skip(t, n, e), body = e + 1, body_n = close - body - (close <= n && t[close - 1].type == T_RBRACE);
        if (body_n < 0) body_n = 0;
        flush(p, &d, w);
        if (at) {
            at_rule(p, t + i, e - i, body - i, body_n, w);
        } else if (e > i) {
            CssSelMode m = {0, w->parent ? REL_NESTED : w->at.scope ? REL_SCOPE : REL_NONE, w->parent, 0};
            CssSelList *l = k_arena_alloc(p->a, sizeof(*l));
            if (css_parse_selectors(p->a, t + i, e - i, &m, l)) {
                Place q = *w;
                q.parent = l;
                q.depth++;
                contents(p, t + body, body_n, &q);
                w->kept = q.kept ? q.kept : w->kept;
            }
        }
        i = close;
    }
    flush(p, &d, w);
    k_free(d.v);
}

CssSheet *css_sheet_parse(const char *text, size_t n, const char *base) {
    CssSheet *s = k_alloc(sizeof(*s));
    Sheet p = {s, &s->arena, NULL, 0};
    /* absolute addresses need an @import string resolved as well as url() */
    p.t = css_tokenize(p.a, text, n, base, &p.n);
    for (int i = 0; i + 1 < p.n; i++) {
        if (p.t[i].type != T_AT || k_stricmp(p.t[i].s, "import") || p.t[i + 1].type != T_STRING) continue;
        char *u = web_url_resolve(base ? base : "", p.t[i + 1].s);
        ((CssTok *)p.t)[i + 1].s = k_arena_strdup(p.a, u);
        k_free(u);
    }
    Place w;
    memset(&w, 0, sizeof(w));
    contents(&p, p.t, p.n, &w);
    return s;
}

void css_sheet_free(CssSheet *s) {
    if (!s) return;
    k_free(s->rules);
    k_free(s->imports);
    k_free(s->faces);
    k_free((void *)s->layers);
    k_free(s->counters);
    k_arena_free(&s->arena);
    k_free(s);
}
