/* Which declarations win, and the computed style that results. */
#include "web/css/css.h"
#include "web/css/hints.h"

#define BUCKETS 512
#define MAX_PROPS 256

typedef struct Entry {
    const CssRule *rule;
    int origin, next; /* next in the same bucket, -1 ends */
} Entry;

typedef struct Match {
    const CssBlock *block;
    u32 spec;
    int order, origin, pseudo;
} Match;

/* Elements with the same parent style and the same rules share one Style. In a
 * novel this turns ten thousand paragraphs into a handful of computations. */
typedef struct Shared {
    struct Shared *next;
    const Style *parent;
    const CssBlock **blocks;
    int n, kind;
    Style *style;
} Shared;

typedef struct Interned {
    struct Interned *next;
    const char *text;
    CssBlock *block;
} Interned;

struct CssCascade {
    KArena *a;
    const WebView *view;
    Entry *entries;
    int nentries, centries;
    int bucket[BUCKETS + 1]; /* the last one is for selectors without a key */
    Shared *shared[1024];
    Interned *interned[256];
    Match *m;
    int nm, cm;
    float root_size;
    const char *base;
    CssTok *subst; /* scratch for var() */
    int nsubst, csubst;
};

CssCascade *css_cascade_new(KArena *a, const WebView *v) {
    CssCascade *c = k_alloc(sizeof(*c));
    c->a = a;
    c->view = v;
    for (int i = 0; i <= BUCKETS; i++) c->bucket[i] = -1;
    return c;
}

void css_cascade_free(CssCascade *c) {
    k_free(c->entries);
    k_free(c->m);
    k_free(c->subst);
    k_free(c);
}

void css_cascade_add(CssCascade *c, const CssSheet *s, int origin, const CssMedia *media) {
    const CssMedia *last = NULL;
    int last_ok = 1;
    if (!css_media_match(media, c->view)) return;
    for (int i = 0; i < s->nrules; i++) {
        const CssRule *r = &s->rules[i];
        if (r->media != last) {
            last = r->media;
            last_ok = css_media_match(last, c->view);
        }
        if (!last_ok) continue;
        int b = r->sel->key ? (int)(r->sel->key % BUCKETS) : BUCKETS;
        Entry e = {r, origin, c->bucket[b]};
        K_PUSH(c->entries, c->nentries, c->centries, e);
        c->bucket[b] = c->nentries - 1;
    }
}

/* ---- matching ---------------------------------------------------------------- */

static void collect(CssCascade *c, const WebNode *n, int bucket, u32 key) {
    for (int i = c->bucket[bucket]; i >= 0; i = c->entries[i].next) {
        const CssSelector *s = c->entries[i].rule->sel;
        if (s->key != key || !css_match(s, n)) continue;
        Match m = {c->entries[i].rule->block, s->spec, i, c->entries[i].origin, s->pseudo};
        K_PUSH(c->m, c->nm, c->cm, m);
    }
}

static int before(const Match *a, const Match *b) {
    if (a->origin != b->origin) return a->origin < b->origin;
    if (a->spec != b->spec) return a->spec < b->spec;
    return a->order < b->order;
}

static void match_all(CssCascade *c, const WebNode *n) {
    c->nm = 0;
    collect(c, n, (int)(n->hash % BUCKETS), n->hash);
    if (n->id && n->id_hash) collect(c, n, (int)(n->id_hash % BUCKETS), n->id_hash);
    for (int i = 0; i < n->nclasses; i++) collect(c, n, (int)(n->class_hash[i] % BUCKETS), n->class_hash[i]);
    collect(c, n, BUCKETS, 0);
    for (int i = 1; i < c->nm; i++) { /* insertion sort: a few rules per element */
        Match m = c->m[i];
        int k = i;
        for (; k && before(&m, &c->m[k - 1]); k--) c->m[k] = c->m[k - 1];
        c->m[k] = m;
    }
}

static CssBlock *intern(CssCascade *c, const char *text, size_t n) {
    Interned **slot = &c->interned[web_name_hash(text, n) % 256];
    for (Interned *i = *slot; i; i = i->next)
        if (!strncmp(i->text, text, n) && !i->text[n]) return i->block;
    Interned *i = k_arena_alloc(c->a, sizeof(*i));
    i->text = k_arena_strndup(c->a, text, n);
    i->block = css_block_parse(c->a, text, n, c->base);
    i->next = *slot;
    return (*slot = i)->block;
}

/* ---- var() ----------------------------------------------------------------------- */

static int substitute(CssCascade *c, const CssVar *vars, const CssTok *t, int n, int depth) {
    if (depth > 12) return 0;
    for (int i = 0; i < n;) {
        if (!css_func(&t[i], "var")) {
            if (c->nsubst > 4096) return 0;
            K_PUSH(c->subst, c->nsubst, c->csubst, t[i]);
            i++;
            continue;
        }
        int e = css_skip(t, n, i), comma = css_comma(t, e - 1, i + 1);
        const CssVar *v = vars;
        while (v && i + 1 < e && strcmp(v->name, t[i + 1].s)) v = v->next;
        if (v && v->n) {
            if (!substitute(c, vars, v->v, v->n, depth + 1)) return 0;
        } else if (comma < e - 1) {
            if (!substitute(c, vars, t + comma + 1, e - 1 - comma - 1, depth + 1)) return 0;
        } else {
            return 0;
        }
        i = e;
    }
    return 1;
}

/* ---- computing ------------------------------------------------------------------------ */

typedef struct Winner {
    const CssDecl *d;
    int author;
} Winner;

static void run_block(CssCtx *cx, const CssBlock *b, int important, int author, Winner *win) {
    for (int i = 0; i < b->n; i++) {
        const CssDecl *d = &b->v[i];
        if (d->important != important) continue;
        if (d->prop == CSS_CUSTOM) {
            CssVar *v = k_arena_alloc(cx->arena, sizeof(*v));
            v->name = d->name;
            v->v = d->v;
            v->n = d->n;
            v->next = cx->style->vars;
            cx->style->vars = v;
        } else if (d->prop >= CSS_SHORTHAND) {
            u16 ids[CSS_MAX_LONGHANDS];
            int k = css_shorthand_props(d->prop, ids);
            for (int j = 0; j < k; j++) win[ids[j]].d = d, win[ids[j]].author = author;
        } else {
            win[d->prop].d = d;
            win[d->prop].author = author;
        }
    }
}

static void unset(CssCtx *cx, int id, int use_parent) {
    const CssProp *p = &css_props[id];
    const Style *from = use_parent ? cx->parent : css_initial_style();
    memcpy((char *)cx->style + p->offset, (const char *)from + p->offset, p->size);
    if (id == 1 && !use_parent) cx->style->color.v = cx->view->fg;
    if (id == 0 && !use_parent) cx->style->font_size = 16 * cx->view->font_scale;
}

static void apply(CssCascade *c, CssCtx *cx, int id, const Winner *w) {
    const CssProp *p = &css_props[id];
    const CssDecl *d = w->d;
    const CssTok *t = d->v;
    int n = d->n;
    CssDecl part[CSS_MAX_LONGHANDS];
    if (d->has_var) {
        c->nsubst = 0;
        if (!substitute(c, cx->style->vars, t, n, 0) || !c->nsubst) {
            unset(cx, id, css_prop_inherited(id));
            return;
        }
        n = c->nsubst;
        CssTok *copy = k_arena_alloc(cx->arena, (size_t)n * sizeof(*copy));
        t = memcpy(copy, c->subst, (size_t)n * sizeof(*copy));
        if (d->prop >= CSS_SHORTHAND) {
            int k = css_expand(d->prop, cx->arena, t, n, part);
            for (int i = 0; i < k; i++) {
                if (part[i].prop != id) continue;
                t = part[i].v;
                n = part[i].n;
                k = -1;
            }
            if (k >= 0) {
                unset(cx, id, css_prop_inherited(id));
                return;
            }
        }
    }
    if (n == 1 && t->type == T_IDENT) {
        if (css_is(t, "inherit")) {
            unset(cx, id, 1);
            return;
        }
        if (css_is(t, "initial")) {
            unset(cx, id, 0);
            return;
        }
        if (css_is(t, "unset") || css_is(t, "revert") || css_is(t, "revert-layer")) {
            unset(cx, id, css_prop_inherited(id));
            return;
        }
    }
    union { double align; void *ptr; char bytes[256]; } tmp;
    memset(&tmp, 0, sizeof(tmp));
    cx->author = w->author;
    cx->font_size_prop = id == 0;
    if (p->parse(cx, t, n, p->arg, &tmp) == n) memcpy((char *)cx->style + p->offset, &tmp, p->size);
    else if (d->has_var) unset(cx, id, css_prop_inherited(id));
    cx->font_size_prop = 0;
}

u8 css_blockify(u8 d) {
    switch (d) {
    case DISP_INLINE: case DISP_INLINE_BLOCK: case DISP_ROW_GROUP: case DISP_HEADER_GROUP: case DISP_FOOTER_GROUP: case DISP_ROW:
    case DISP_CELL: case DISP_COLUMN: case DISP_COLUMN_GROUP: case DISP_CAPTION: case DISP_RUBY: case DISP_RUBY_BASE:
    case DISP_RUBY_TEXT: case DISP_TAB: return DISP_BLOCK;
    case DISP_INLINE_TABLE: return DISP_TABLE;
    case DISP_INLINE_FLEX: return DISP_FLEX;
    case DISP_INLINE_GRID: return DISP_GRID;
    }
    return d;
}

/* Backgrounds seen only through the letters are not drawn: the text, usually
 * transparent, takes the first colour of the background instead. */
static void clip_to_text(Style *s, const Style *parent) {
    int text = 0;
    for (int i = 0; i < s->bg_clip.n; i++) text |= ((const u8 *)s->bg_clip.v)[i] == BX_TEXT;
    if (!text) return;
    const CssImage *im = s->bg_image.n ? s->bg_image.v : NULL;
    CssColor ink = s->text_fill.current ? s->color : s->text_fill;
    if (!(ink.v >> 24)) {
        ink = im && im->nstops ? im->stops[0].color : s->background;
        if (ink.current || !(ink.v >> 24)) ink = parent->color;
        s->text_fill = ink;
        s->color = ink;
    }
    s->bg_image.n = 0;
    s->background.v = 0;
    s->background.current = 0;
}

static void finish(Style *s, const Style *parent) {
    if (s->color.current) s->color = parent->color;
    clip_to_text(s, parent);
    if (s->position == POS_ABSOLUTE || s->position == POS_FIXED) s->flt = FLOAT_NONE;
    if (s->flt || s->position == POS_ABSOLUTE || s->position == POS_FIXED || s->position == POS_FOOTNOTE) s->display = css_blockify(s->display);
    for (int i = 0; i < 4; i++)
        if (s->border_style[i] <= BS_HIDDEN) s->border_width[i].v = 0;
    if (s->outline_style <= BS_HIDDEN) s->outline_width.v = 0;
    if (s->rule_style <= BS_HIDDEN) s->rule_width.v = 0;
    if (s->overflow_x == OVER_VISIBLE && s->overflow_y != OVER_VISIBLE && s->overflow_y != OVER_CLIP) s->overflow_x = OVER_AUTO;
    if (s->overflow_y == OVER_VISIBLE && s->overflow_x != OVER_VISIBLE && s->overflow_x != OVER_CLIP) s->overflow_y = OVER_AUTO;
}

/* ---- what the reader prefers --------------------------------------------------------- */

enum { NODE_OTHER, NODE_TEXT, NODE_HEADING }; /* how far the preferences go */

static int node_kind(const WebNode *n) {
    if (n->ns) return NODE_OTHER;
    if (n->tag >= TAG_h1 && n->tag <= TAG_h6) return NODE_HEADING;
    return n->tag == TAG_p || n->tag == TAG_li || n->tag == TAG_div || n->tag == TAG_dd || n->tag == TAG_blockquote ||
           n->tag == TAG_body || n->tag == TAG_section ? NODE_TEXT : NODE_OTHER;
}

/* Fonts whose shapes carry the meaning stay as the author chose. */
static int keeps_font(const CssList *l) {
    static const char *const names[] = {"mono", "courier", "consol", "code", "symbol", "dings", "icon", "awesome", "math"};
    for (int i = 0; i < l->n; i++)
        for (const char *s = ((const char *const *)l->v)[i]; *s; s++)
            for (int k = 0; k < K_COUNT(names); k++)
                if (!k_strnicmp(s, names[k], strlen(names[k]))) return 1;
    return 0;
}

static void prefer(CssCascade *c, Style *s, const Style *parent, int kind) {
    const WebView *v = c->view;
    if (v->font_family && s->font_family.v != parent->font_family.v && !keeps_font(&s->font_family)) {
        /* the author's fonts stay behind it, for the characters it lacks */
        const char **l = k_arena_alloc(c->a, (size_t)(s->font_family.n + 1) * sizeof(*l));
        l[0] = v->font_family;
        for (int i = 0; i < s->font_family.n; i++) l[i + 1] = ((const char *const *)s->font_family.v)[i];
        s->font_family.v = l;
        s->font_family.n++;
    }
    if (v->line_height > 0 && kind != NODE_OTHER) {
        /* tight lines are there for a reason: drop caps, labels */
        int tight = (s->line_height.kind == L_FR && s->line_height.v < 0.9f) ||
                    (s->line_height.kind == L_LEN && s->line_height.v < 0.9f * s->font_size);
        if (!tight) {
            s->line_height.kind = L_FR;
            s->line_height.v = kind == NODE_HEADING ? K_MIN(v->line_height, 1.35f) : v->line_height;
            s->line_factor = 1;
            s->line_min = 0;
        }
    }
    if (v->align) {
        if (kind == NODE_HEADING && s->text_align == TA_JUSTIFY) s->text_align = TA_START;
        if (kind == NODE_TEXT && (s->text_align == TA_START || s->text_align == TA_LEFT || s->text_align == TA_JUSTIFY))
            s->text_align = v->align == 2 ? TA_JUSTIFY : TA_START;
    }
    if (kind == NODE_TEXT && v->letter_spacing != 0) {
        s->letter_spacing.kind = L_LEN;
        s->letter_spacing.v = v->letter_spacing * s->font_size;
    }
    if (kind == NODE_TEXT && v->word_spacing != 0) {
        s->word_spacing.kind = L_LEN;
        s->word_spacing.v = v->word_spacing * s->font_size;
    }
}

static void start_style(CssCascade *c, Style *s, const Style *parent) {
    size_t inherited = offsetof(Style, inherited_end);
    *s = *css_initial_style();
    memcpy(s, parent, inherited);
    (void)c;
}

/* `hints` and `inl` may be NULL. */
static Style *compute(CssCascade *c, const Style *parent, int kind, int pseudo, const CssBlock *hints, const CssBlock *inl) {
    const CssBlock *list[256];
    int author_at = 0, k = 0;
    for (int i = 0; i < c->nm && k < 252; i++)
        if (c->m[i].pseudo == pseudo && c->m[i].origin == 0) list[k++] = c->m[i].block;
    author_at = k;
    if (hints) list[k++] = hints;
    int from = c->nm; /* with too many rules keep the strongest */
    for (int room = 254 - k; from && room; from--)
        if (c->m[from - 1].pseudo == pseudo && c->m[from - 1].origin) room--;
    for (int i = from; i < c->nm; i++)
        if (c->m[i].pseudo == pseudo && c->m[i].origin) list[k++] = c->m[i].block;
    if (inl) list[k++] = inl;

    u64 h = k_hash(list, (size_t)k * sizeof(*list), (u64)(size_t)parent + (u64)kind);
    Shared **slot = &c->shared[h % 1024];
    for (Shared *s = *slot; s; s = s->next)
        if (s->parent == parent && s->kind == kind && s->n == k && !memcmp(s->blocks, list, (size_t)k * sizeof(*list))) return s->style;

    Style *s = k_arena_alloc(c->a, sizeof(*s));
    start_style(c, s, parent);
    Winner win[MAX_PROPS];
    memset(win, 0, sizeof(win));
    CssCtx cx = {c->a, parent, s, c->view, c->root_size, 0, 0, 0};
    for (int i = 0; i < k; i++) run_block(&cx, list[i], 0, i >= author_at, win);
    for (int i = author_at; i < k; i++) run_block(&cx, list[i], 1, 1, win);
    for (int i = 0; i < author_at; i++) run_block(&cx, list[i], 1, 0, win);
    for (int i = 0; i < css_prop_count; i++)
        if (win[i].d) apply(c, &cx, i, &win[i]);
    finish(s, parent);
    prefer(c, s, parent, kind);

    Shared *e = k_arena_alloc(c->a, sizeof(*e));
    e->parent = parent;
    e->blocks = memcpy(k_arena_alloc(c->a, (size_t)k * sizeof(*list) + 1), list, (size_t)k * sizeof(*list));
    e->n = k;
    e->kind = kind;
    e->style = s;
    e->next = *slot;
    *slot = e;
    return s;
}

Style *css_anonymous_style(KArena *a, const Style *parent, u8 display) {
    Style *s = k_arena_alloc(a, sizeof(*s));
    start_style(NULL, s, parent);
    s->display = display;
    for (int i = 0; i < 4; i++) s->border_width[i].v = 0; /* "medium" counts only with a border style */
    return s;
}

void css_cascade_run(CssCascade *c, WebNode *root, const char *base_url) {
    Style *base = k_arena_alloc(c->a, sizeof(*base));
    *base = *css_initial_style();
    base->color.v = c->view->fg;
    base->fill.color.v = c->view->dark ? css_dark_adapt(0xFF000000, c->view) : 0xFF000000;
    base->font_size = 16 * c->view->font_scale;
    if (c->view->font_family) { /* books that name no font at all */
        const char **l = k_arena_alloc(c->a, 2 * sizeof(*l));
        l[0] = c->view->font_family;
        l[1] = "serif";
        base->font_family.v = l;
        base->font_family.n = 2;
    }
    c->root_size = base->font_size;
    c->base = base_url;
    KBuf hints = {0};
    for (WebNode *n = root; n;) {
        if (!n->name) {
            n = web_next_node(n, root);
            continue;
        }
        const Style *parent = n->parent ? n->parent->style : base;
        match_all(c, n);
        hints.len = 0;
        web_hints(n, &hints);
        CssBlock *h = hints.len ? intern(c, (char *)hints.data, hints.len) : NULL, *inl = NULL;
        const char *st = web_attr(n, "style");
        if (st && *st) inl = intern(c, st, strlen(st));
        n->style = compute(c, parent, node_kind(n), 0, h, inl);
        if (n == root) c->root_size = n->style->font_size;
        u32 seen = 0;
        for (int i = 0; i < c->nm; i++) seen |= 1u << c->m[i].pseudo;
        for (int p = 1; p < PSEUDO_COUNT && seen > 1; p++) {
            if (!(seen >> p & 1)) continue;
            Style *s = compute(c, n->style, NODE_OTHER, p, NULL, NULL);
            if ((p == PSEUDO_BEFORE || p == PSEUDO_AFTER) && (s->content.n < 0 || s->display == DISP_NONE)) continue;
            if (!n->pseudo) n->pseudo = k_arena_alloc(c->a, sizeof(*n->pseudo));
            n->pseudo->v[p] = s;
        }
        n = n->tag == TAG_head || n->style->display == DISP_NONE ? web_skip_node(n, root) : web_next_node(n, root);
    }
    k_buf_free(&hints);
}
