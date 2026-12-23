/* Selectors Level 3, plus :is() :where() :not() with lists and :has()-free Level 4 bits. */
#include "web/css/css.h"

enum { S_ANY, S_TYPE, S_ID, S_CLASS, S_ATTR, S_NOT, S_IS, S_ROOT, S_EMPTY, S_LINK, S_LANG, S_DIR, S_NTH_CHILD, S_NTH_LAST_CHILD,
       S_NTH_OF_TYPE, S_NTH_LAST_OF_TYPE, S_ONLY_CHILD, S_ONLY_OF_TYPE, S_CHECKED, S_DISABLED, S_ENABLED, S_NEVER };

#define SPEC_ID (1u << 20)
#define SPEC_CLASS (1u << 10)

/* ---- parsing ---------------------------------------------------------------- */

typedef struct Sel {
    KArena *a;
    const CssTok *t;
    int n, i, depth;
} Sel;

static int delim(const Sel *s, int i, char c) { return i < s->n && s->t[i].type == T_DELIM && s->t[i].ch == c; }

/* an+b, "odd", "even", in the odd shapes the tokenizer leaves it in */
static int nth(const CssTok *t, int n, int *a, int *b) {
    char s[64];
    size_t k = 0;
    if (css_is(t, "odd")) return *a = 2, *b = 1, 1;
    if (css_is(t, "even")) return *a = 2, *b = 0, 1;
    KBuf buf = {0};
    for (int i = 0; i < n; i++) {
        if (css_is(&t[i], "of")) break;
        if (t[i].type == T_NUMBER) k_buf_fmt(&buf, t[i].num >= 0 && i ? "+%d" : "%d", (int)K_CLAMP(t[i].num, -1e6f, 1e6f));
        else if (t[i].type == T_DIM) k_buf_fmt(&buf, "%d%s", (int)K_CLAMP(t[i].num, -1e6f, 1e6f), t[i].s);
        else if (t[i].type == T_IDENT) k_buf_str(&buf, t[i].s);
        else if (t[i].type == T_DELIM) k_buf_byte(&buf, (u8)t[i].ch);
        else break;
    }
    k_strlcpy(s, k_buf_cstr(&buf), sizeof(s));
    k_buf_free(&buf);
    for (const char *q = s; *q; q++)
        if (*q != '+' || (k && s[k - 1] != '+' && s[k - 1] != '-')) s[k++] = *q; /* "+-3" -> "-3" */
    s[k] = 0;
    const char *q = strpbrk(s, "nN"), *e;
    if (!q) {
        *a = 0;
        *b = (int)k_strtod(s, &e);
        return e != s && !*e;
    }
    if (q == s || (q == s + 1 && s[0] == '+')) *a = 1;
    else if (q == s + 1 && s[0] == '-') *a = -1;
    else *a = (int)k_strtod(s, &e);
    *b = 0;
    q++;
    if (!*q) return 1;
    if (*q == '-' && q[1] == '+') return 0;
    if (*q == '+' && q[1] == '-') q++;
    *b = (int)k_strtod(q, &e);
    return e != q && !*e;
}

static int pseudo_class(Sel *s, CssSimple *v, u32 *spec) {
    static const struct { const char *name; u8 kind; int a, b; } simple[] = {
        {"root", S_ROOT, 0, 0}, {"empty", S_EMPTY, 0, 0}, {"link", S_LINK, 0, 0}, {"any-link", S_LINK, 0, 0},
        {"first-child", S_NTH_CHILD, 0, 1}, {"last-child", S_NTH_LAST_CHILD, 0, 1}, {"only-child", S_ONLY_CHILD, 0, 0},
        {"first-of-type", S_NTH_OF_TYPE, 0, 1}, {"last-of-type", S_NTH_LAST_OF_TYPE, 0, 1}, {"only-of-type", S_ONLY_OF_TYPE, 0, 0},
        {"checked", S_CHECKED, 0, 0}, {"disabled", S_DISABLED, 0, 0}, {"enabled", S_ENABLED, 0, 0}, {"visited", S_NEVER, 0, 0},
        {"hover", S_NEVER, 0, 0}, {"active", S_NEVER, 0, 0}, {"focus", S_NEVER, 0, 0}, {"focus-within", S_NEVER, 0, 0},
        {"focus-visible", S_NEVER, 0, 0}, {"target", S_NEVER, 0, 0}, {"fullscreen", S_NEVER, 0, 0}, {"defined", S_ANY, 0, 0},
        {"read-only", S_ANY, 0, 0}, {"scope", S_ROOT, 0, 0}};
    const CssTok *t = &s->t[s->i];
    *spec += SPEC_CLASS;
    if (t->type == T_IDENT) {
        for (int i = 0; i < K_COUNT(simple); i++) {
            if (!css_is(t, simple[i].name)) continue;
            v->kind = simple[i].kind;
            v->a = simple[i].a;
            v->b = simple[i].b;
            s->i++;
            return 1;
        }
        return 0;
    }
    if (t->type != T_FUNC) return 0;
    int e = css_skip(s->t, s->n, s->i), at = s->i + 1, m = e - 1 - at;
    s->i = e;
    if (m < 1) return 0;
    const CssTok *in = s->t + at;
    if (css_func(t, "not") || css_func(t, "is") || css_func(t, "where") || css_func(t, "matches") || css_func(t, "-webkit-any") ||
        css_func(t, "-moz-any")) {
        v->kind = css_func(t, "not") ? S_NOT : S_IS;
        if (!css_parse_selectors(s->a, in, m, v->kind == S_IS, s->depth + 1, &v->list)) return 0;
        *spec -= SPEC_CLASS;
        u32 best = 0;
        for (int i = 0; i < v->list.n; i++) {
            if (v->list.v[i].pseudo) return 0;
            best = K_MAX(best, v->list.v[i].spec);
        }
        if (!css_func(t, "where")) *spec += best;
        return 1;
    }
    if (css_func(t, "lang") || css_func(t, "dir")) {
        v->kind = css_func(t, "lang") ? S_LANG : S_DIR;
        KBuf b = {0}; /* space separated ranges */
        for (int i = 0; i < m; i++)
            if (in[i].type == T_IDENT || in[i].type == T_STRING) k_buf_str(&b, in[i].s), k_buf_byte(&b, ' ');
        v->value = k_arena_strdup(s->a, k_buf_cstr(&b));
        k_buf_free(&b);
        return 1;
    }
    v->kind = css_func(t, "nth-child") ? S_NTH_CHILD : css_func(t, "nth-last-child") ? S_NTH_LAST_CHILD
            : css_func(t, "nth-of-type") ? S_NTH_OF_TYPE : css_func(t, "nth-last-of-type") ? S_NTH_LAST_OF_TYPE : 0;
    return v->kind && nth(in, m, &v->a, &v->b);
}

static int attribute(Sel *s, CssSimple *v) {
    int e = css_skip(s->t, s->n, s->i), i = s->i + 1;
    s->i = e--;
    /* [ns|name] and [*|name]: the prefix is ignored */
    if (i + 1 < e && s->t[i + 1].type == T_DELIM && s->t[i + 1].ch == '|' && i + 2 < e && s->t[i + 2].type == T_IDENT) i += 2;
    if (i < e && s->t[i].type == T_DELIM && s->t[i].ch == '|') i++;
    if (i >= e || s->t[i].type != T_IDENT) return 0;
    char *name = k_arena_strdup(s->a, s->t[i++].s);
    for (char *q = name; *q; q++)
        if (*q >= 'A' && *q <= 'Z') *q += 32;
    v->kind = S_ATTR;
    v->name = name;
    if (i >= e) return 1;
    if (s->t[i].type != T_DELIM) return 0;
    v->op = (u8)s->t[i].ch;
    if (v->op != '=') {
        if (!strchr("~|^$*", v->op) || !(i + 1 < e && s->t[i + 1].type == T_DELIM && s->t[i + 1].ch == '=')) return 0;
        i++;
    }
    i++;
    if (i >= e || (s->t[i].type != T_IDENT && s->t[i].type != T_STRING)) return 0;
    v->value = s->t[i++].s;
    if (i < e && css_is(&s->t[i], "i")) v->icase = 1;
    /* HTML says these compare without case */
    if (!strcmp(name, "type") || !strcmp(name, "align") || !strcmp(name, "dir")) v->icase = 1;
    return 1;
}

static int pseudo_element(const char *name) {
    static const char *const names[] = {"before", "after", "first-line", "first-letter", "marker"};
    for (int i = 0; i < K_COUNT(names); i++)
        if (!k_stricmp(names[i], name)) return i + 1;
    return 0;
}

static int compound(Sel *s, CssCompound *c, CssSelector *sel) {
    CssSimple v[24];
    int k = 0, start = s->i;
    while (s->i < s->n && (s->i == start || !s->t[s->i].ws)) {
        const CssTok *t = &s->t[s->i];
        if (k == K_COUNT(v) || sel->pseudo) return 0;
        CssSimple *p = &v[k];
        memset(p, 0, sizeof(*p));
        if (t->type == T_IDENT || delim(s, s->i, '*')) {
            if (s->i != start && !delim(s, s->i - 1, '|')) return 0;
            if (delim(s, s->i + 1, '|') && !delim(s, s->i + 2, '=')) { /* ns|name */
                s->i += 2;
                continue;
            }
            p->kind = t->type == T_IDENT ? S_TYPE : S_ANY;
            if (p->kind == S_TYPE) {
                p->name = t->s;
                p->hash = web_name_hash(t->s, strlen(t->s));
                sel->spec++;
            }
            s->i++;
        } else if (t->type == T_HASH) {
            p->kind = S_ID;
            p->name = t->s;
            p->hash = web_name_hash(t->s, strlen(t->s));
            sel->spec += SPEC_ID;
            s->i++;
        } else if (delim(s, s->i, '.') && s->i + 1 < s->n && s->t[s->i + 1].type == T_IDENT) {
            p->kind = S_CLASS;
            p->name = s->t[s->i + 1].s;
            p->hash = web_name_hash(p->name, strlen(p->name));
            sel->spec += SPEC_CLASS;
            s->i += 2;
        } else if (t->type == T_LBRACK) {
            sel->spec += SPEC_CLASS;
            if (!attribute(s, p)) return 0;
        } else if (t->type == T_COLON) {
            s->i++;
            if (s->i >= s->n) return 0;
            int two = s->t[s->i].type == T_COLON;
            if (two) s->i++;
            if (s->i >= s->n) return 0;
            int pe = s->t[s->i].type == T_IDENT ? pseudo_element(s->t[s->i].s) : 0;
            if (pe || two) {
                sel->pseudo = (u8)(pe ? pe : PSEUDO_IGNORED);
                sel->spec++;
                s->i = css_skip(s->t, s->n, s->i);
                p->kind = S_ANY;
            } else if (!pseudo_class(s, p, &sel->spec)) {
                return 0;
            }
        } else {
            break;
        }
        k++;
    }
    if (s->i == start) return 0;
    c->v = memcpy(k_arena_alloc(s->a, (size_t)k * sizeof(*v) + 1), v, (size_t)k * sizeof(*v));
    c->n = k;
    return 1;
}

static void choose_key(CssSelector *sel) {
    const CssCompound *r = sel->right;
    int best = 0;
    for (int i = 0; i < r->n; i++) {
        int rank = r->v[i].kind == S_ID ? 3 : r->v[i].kind == S_CLASS ? 2 : r->v[i].kind == S_TYPE ? 1 : 0;
        if (rank <= best) continue;
        best = rank;
        sel->key = r->v[i].hash;
    }
}

static int selector(Sel *s, CssSelector *out) {
    char comb = 0;
    memset(out, 0, sizeof(*out));
    for (int count = 0; count < 64; count++) {
        CssCompound *c = k_arena_alloc(s->a, sizeof(*c));
        if (s->i >= s->n || out->pseudo || !compound(s, c, out)) return 0;
        c->left = out->right;
        c->comb = comb;
        out->right = c;
        if (s->i >= s->n) {
            choose_key(out);
            return 1;
        }
        const CssTok *t = &s->t[s->i];
        comb = ' ';
        if (t->type == T_DELIM && strchr(">+~", t->ch)) comb = t->ch, s->i++;
        else if (!t->ws) return 0;
    }
    return 0;
}
int css_parse_selectors(KArena *a, const CssTok *t, int n, int forgiving, int depth, CssSelList *out) {
    CssSelector *v = NULL;
    int nv = 0, cap = 0, ok = depth < 8;
    for (int i = 0; i < n && ok;) {
        int e = css_comma(t, n, i);
        Sel s = {a, t + i, e - i, 0, depth};
        CssSelector sel;
        if (selector(&s, &sel) && s.i >= s.n) K_PUSH(v, nv, cap, sel);
        else if (!forgiving) ok = 0;
        i = e + 1;
    }
    if (ok) {
        out->v = k_arena_alloc(a, (size_t)nv * sizeof(*v) + 1);
        if (nv) memcpy(out->v, v, (size_t)nv * sizeof(*v));
        out->n = nv;
    }
    k_free(v);
    return ok && (nv || forgiving);
}

/* ---- matching ------------------------------------------------------------------ */

static int in_words(const char *list, const char *word, int icase) {
    size_t n = strlen(word);
    if (!n) return 0;
    for (const char *s = list; *s;) {
        size_t k = strcspn(s, " \t\r\n\f");
        if (k == n && !(icase ? k_strnicmp(s, word, n) : strncmp(s, word, n))) return 1;
        s += k;
        s += strspn(s, " \t\r\n\f");
    }
    return 0;
}

static int attr_match(const CssSimple *v, const WebNode *n) {
    const char *a = web_attr(n, v->name);
    if (!a) return 0;
    if (!v->op) return 1;
    size_t la = strlen(a), lv = strlen(v->value);
    int (*cmp)(const char *, const char *, size_t) = v->icase ? k_strnicmp : strncmp;
    switch (v->op) {
    case '=': return la == lv && !cmp(a, v->value, la);
    case '~': return in_words(a, v->value, v->icase);
    case '|': return la >= lv && !cmp(a, v->value, lv) && (a[lv] == 0 || a[lv] == '-');
    case '^': return lv && la >= lv && !cmp(a, v->value, lv);
    case '$': return lv && la >= lv && !cmp(a + la - lv, v->value, lv);
    case '*':
        for (size_t i = 0; lv && i + lv <= la; i++)
            if (!cmp(a + i, v->value, lv)) return 1;
    }
    return 0;
}

static const WebNode *sibling(const WebNode *n, int back) {
    do n = back ? n->prev : n->next;
    while (n && !n->name);
    return n;
}

static int nth_match(const CssSimple *v, const WebNode *n, int back, int of_type) {
    int pos = 1;
    for (const WebNode *s = sibling(n, back); s; s = sibling(s, back))
        if ((!of_type || (s->hash == n->hash && !strcmp(s->name, n->name))) && ++pos > v->b && !v->a) return 0;
    int d = pos - v->b;
    return v->a ? d % v->a == 0 && d / v->a >= 0 : d == 0;
}

static int lang_match(const char *ranges, const WebNode *n) {
    const char *lang = NULL;
    for (; n && !lang; n = n->parent) lang = web_attr(n, "lang");
    if (!lang) return 0;
    for (const char *s = ranges; *s;) {
        size_t k = strcspn(s, " ");
        if (k && !k_strnicmp(s, lang, k) && (lang[k] == 0 || lang[k] == '-')) return 1;
        s += k;
        s += strspn(s, " ");
    }
    return 0;
}

static int complex_match(const CssCompound *c, const WebNode *n, int *budget);

static int list_match(const CssSelList *l, const WebNode *n, int *budget) {
    for (int i = 0; i < l->n; i++)
        if (complex_match(l->v[i].right, n, budget)) return 1;
    return 0;
}

static int simple_match(const CssSimple *v, const WebNode *n, int *budget) {
    switch (v->kind) {
    case S_ANY: return 1;
    case S_TYPE: return n->hash == v->hash && !k_stricmp(n->name, v->name);
    case S_ID: return n->id && n->id_hash == v->hash && !strcmp(n->id, v->name);
    case S_CLASS:
        for (int i = 0; i < n->nclasses; i++)
            if (n->class_hash[i] == v->hash && !strcmp(n->classes[i], v->name)) return 1;
        return 0;
    case S_ATTR: return attr_match(v, n);
    case S_NOT: return !list_match(&v->list, n, budget);
    case S_IS: return list_match(&v->list, n, budget);
    case S_ROOT: return n->tag == TAG_html;
    case S_EMPTY:
        for (const WebNode *c = n->first; c; c = c->next)
            if (c->name || c->text_len) return 0;
        return 1;
    case S_LINK: return n->tag == TAG_a && web_attr(n, "href") != NULL;
    case S_LANG: return lang_match(v->value, n);
    case S_DIR: {
        const char *dir = NULL;
        for (; n && !dir; n = n->parent) dir = web_attr(n, "dir");
        return !k_strnicmp(v->value, dir ? dir : "ltr", 3);
    }
    case S_NTH_CHILD: return nth_match(v, n, 1, 0);
    case S_NTH_LAST_CHILD: return nth_match(v, n, 0, 0);
    case S_NTH_OF_TYPE: return nth_match(v, n, 1, 1);
    case S_NTH_LAST_OF_TYPE: return nth_match(v, n, 0, 1);
    case S_ONLY_CHILD: return !sibling(n, 0) && !sibling(n, 1);
    case S_ONLY_OF_TYPE: {
        CssSimple first = {S_NTH_OF_TYPE, 0, 0, 0, 0, NULL, NULL, {NULL, 0}, 0, 1};
        return nth_match(&first, n, 0, 1) && nth_match(&first, n, 1, 1);
    }
    case S_CHECKED: return web_attr(n, "checked") || web_attr(n, "selected");
    case S_DISABLED: return web_attr(n, "disabled") != NULL;
    case S_ENABLED: return (n->tag == TAG_input || n->tag == TAG_button || n->tag == TAG_select || n->tag == TAG_textarea) &&
                           !web_attr(n, "disabled");
    }
    return 0;
}

/* The budget keeps "a b c d ..." on a deep tree from taking exponential time. */
static int complex_match(const CssCompound *c, const WebNode *n, int *budget) {
    for (;;) {
        if (--*budget < 0) return 0;
        for (int i = 0; i < c->n; i++)
            if (!simple_match(&c->v[i], n, budget)) return 0;
        const CssCompound *l = c->left;
        if (!l) return 1;
        if (c->comb == '>') {
            n = n->parent;
            if (!n) return 0;
        } else if (c->comb == '+') {
            n = sibling(n, 1);
            if (!n) return 0;
        } else {
            for (n = c->comb == '~' ? sibling(n, 1) : n->parent; n; n = c->comb == '~' ? sibling(n, 1) : n->parent)
                if (complex_match(l, n, budget)) return 1;
            return 0;
        }
        c = l;
    }
}

int css_match(const CssSelector *s, const WebNode *n) {
    int budget = 20000;
    return complex_match(s->right, n, &budget);
}
