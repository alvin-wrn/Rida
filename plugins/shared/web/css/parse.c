/* From text to rules. What is not understood is skipped as the grammar says. */
#include "web/css/css.h"

typedef struct Sheet {
    CssSheet *s;
    KArena *a;
    const CssTok *t;
    int n;
} Sheet;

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

/* Declarations separated by ';'. Nested blocks inside are skipped. */
static CssBlock *block(KArena *a, const CssTok *t, int n) {
    Decls d = {NULL, 0, 0};
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && t[e].type != T_SEMI) {
            int brace = t[e].type == T_LBRACE;
            e = css_skip(t, n, e);
            if (brace) break; /* a nested rule ends without ';' */
        }
        declaration(a, t + i, e - i, &d);
        i = e < n && t[e].type == T_SEMI ? e + 1 : K_MAX(e, i + 1);
    }
    CssBlock *b = k_arena_alloc(a, sizeof(*b));
    b->v = k_arena_alloc(a, (size_t)d.n * sizeof(*d.v) + 1);
    if (d.n) memcpy(b->v, d.v, (size_t)d.n * sizeof(*d.v));
    b->n = d.n;
    k_free(d.v);
    return b;
}

CssBlock *css_block_parse(KArena *a, const char *text, size_t n, const char *base) {
    int k;
    CssTok *t = css_tokenize(a, text, n, base, &k);
    return block(a, t, k);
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

static void rules(Sheet *p, const CssTok *t, int n, const CssMedia *media, int depth);

static void at_rule(Sheet *p, const CssTok *t, int prelude, int body, int body_n, const CssMedia *media, int depth) {
    const CssTok *in = t + 1;
    int n = prelude - 1;
    if (css_is(&t[0], "")) return;
    const char *name = t[0].s;
    if (!k_stricmp(name, "import") && n >= 1 && (in->type == T_URL || in->type == T_STRING)) {
        CssImport im = {in->s, media};
        int i = 1;
        while (i < n && (css_is(&in[i], "layer") || css_func(&in[i], "layer") || css_func(&in[i], "supports"))) i = css_skip(in, n, i);
        if (i < n) {
            CssMedia *m = k_arena_alloc(p->a, sizeof(*m));
            m->t = in + i;
            m->n = n - i;
            m->outer = media;
            im.media = m;
        }
        K_PUSH(p->s->imports, p->s->nimports, p->s->cimports, im);
        return;
    }
    if (body < 0) return;
    const CssTok *b = t + body;
    if (!k_stricmp(name, "media")) {
        CssMedia *m = k_arena_alloc(p->a, sizeof(*m));
        m->t = in;
        m->n = n;
        m->outer = media;
        rules(p, b, body_n, m, depth + 1);
    } else if (!k_stricmp(name, "supports")) {
        if (css_supports(in, n)) rules(p, b, body_n, media, depth + 1);
    } else if (!k_stricmp(name, "layer") || !k_stricmp(name, "scope") || !k_stricmp(name, "document")) {
        rules(p, b, body_n, media, depth + 1);
    } else if (!k_stricmp(name, "font-face")) {
        font_face(p, b, body_n);
    }
}

static void rules(Sheet *p, const CssTok *t, int n, const CssMedia *media, int depth) {
    if (depth > 8) return;
    for (int i = 0; i < n;) {
        if (t[i].type == T_SEMI || t[i].type == T_RBRACE) {
            i++;
            continue;
        }
        int at = t[i].type == T_AT, e = i;
        while (e < n && t[e].type != T_LBRACE && !(at && t[e].type == T_SEMI)) {
            if (t[e].type == T_RBRACE) break; /* stray brace: drop what came before */
            e = css_skip(t, n, e);
        }
        if (e < n && t[e].type == T_LBRACE) {
            int close = css_skip(t, n, e), body = e + 1, body_n = close - body - (close <= n && t[close - 1].type == T_RBRACE);
            if (body_n < 0) body_n = 0;
            if (at) {
                at_rule(p, t + i, e - i, body - i, body_n, media, depth);
            } else {
                CssSelList l;
                if (e > i && css_parse_selectors(p->a, t + i, e - i, 0, 0, &l)) {
                    CssBlock *b = block(p->a, t + body, body_n);
                    for (int k = 0; k < l.n && b->n; k++) {
                        if (l.v[k].pseudo == PSEUDO_IGNORED) continue;
                        CssRule r = {&l.v[k], b, media};
                        K_PUSH(p->s->rules, p->s->nrules, p->s->crules, r);
                    }
                }
            }
            i = close;
        } else {
            if (at) at_rule(p, t + i, e - i, -1, 0, media, depth);
            i = e + 1;
        }
    }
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
    rules(&p, p.t, p.n, NULL, 0);
    return s;
}

void css_sheet_free(CssSheet *s) {
    if (!s) return;
    k_free(s->rules);
    k_free(s->imports);
    k_free(s->faces);
    k_arena_free(&s->arena);
    k_free(s);
}
