/* Which declarations win, and the computed style that results. */
#include "web/css/css.h"
#include "web/css/hints.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define BUCKETS 512
#define MAX_PROPS 256

typedef struct Entry {
    const CssRule *rule;
    int origin, next; /* next in the same bucket, -1 ends */
    int layer;        /* index in CssCascade.layers */
} Entry;

typedef struct Match {
    const CssBlock *block;
    u32 spec;
    int order, origin, pseudo;
    int layer;        /* its rank */
} Match;

/* Cascade layers of all the sheets. The first one is "no layer". */
typedef struct Layer {
    const char *name;
    int outer, rank;
} Layer;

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
    Layer *layers;
    int nlayers, clayers;
    int walk;      /* see CssFind */
};

CssCascade *css_cascade_new(KArena *a, const WebView *v) {
    CssCascade *c = k_alloc(sizeof(*c));
    c->a = a;
    c->view = v;
    for (int i = 0; i <= BUCKETS; i++) c->bucket[i] = -1;
    Layer none = {NULL, -1, 0};
    K_PUSH(c->layers, c->nlayers, c->clayers, none);
    return c;
}

void css_cascade_free(CssCascade *c) {
    k_free(c->entries);
    k_free(c->m);
    k_free(c->subst);
    k_free(c->layers);
    k_free(c);
}

/* ---- layers ------------------------------------------------------------------- */

static int layer_id(CssCascade *c, const CssLayer *l, int outer) {
    if (!l) return outer;
    outer = layer_id(c, l->outer, outer);
    for (int i = 1; i < c->nlayers && l->name; i++)
        if (c->layers[i].outer == outer && c->layers[i].name && !strcmp(c->layers[i].name, l->name)) return i;
    if (c->nlayers > 4 * CSS_MAX_LAYERS) return outer;
    Layer made = {l->name, outer, 0};
    K_PUSH(c->layers, c->nlayers, c->clayers, made);
    return c->nlayers - 1;
}

/* Layers inside another come before what is loose in it. */
static int rank_layers(CssCascade *c, int at, int next) {
    for (int i = at + 1; i < c->nlayers; i++)
        if (c->layers[i].outer == at) next = rank_layers(c, i, next);
    c->layers[at].rank = next;
    return next + 1;
}

int css_cascade_layers(CssCascade *c, const CssSheet *s, int until, int outer, const CssLayer *last) {
    for (int i = 0; i < until && i < s->nlayers; i++)
        if (s->layers[i]->name && css_media_match(s->layers[i]->media, c->view)) layer_id(c, s->layers[i], outer);
    return layer_id(c, last, outer);
}

void css_cascade_add(CssCascade *c, const CssSheet *s, int origin, int outer) {
    const CssWhere *last = NULL;
    int last_ok = 1, layer = outer, ids[CSS_MAX_LAYERS];
    for (int i = 0; i < s->nlayers; i++) { /* anonymous ones are new each time */
        const CssLayer *l = s->layers[i];
        ids[i] = css_media_match(l->media, c->view) ? 0 : -1;
        if (ids[i] < 0) continue;
        int up = l->outer ? ids[l->outer->id] : outer;
        CssLayer own = {l->name, NULL, NULL, 0};
        ids[i] = layer_id(c, &own, K_MAX(up, 0));
    }
    for (int i = 0; i < s->nrules; i++) {
        const CssRule *r = &s->rules[i];
        if (r->at != last) {
            last = r->at;
            last_ok = css_media_match(last->media, c->view);
            layer = last->layer ? K_MAX(ids[last->layer->id], 0) : outer;
        }
        if (!last_ok) continue;
        int b = r->sel->key ? (int)(r->sel->key % BUCKETS) : BUCKETS;
        Entry e = {r, origin, c->bucket[b], layer};
        K_PUSH(c->entries, c->nentries, c->centries, e);
        c->bucket[b] = c->nentries - 1;
    }
}

/* ---- matching ---------------------------------------------------------------- */

static void collect(CssCascade *c, const WebNode *n, int bucket, u32 key) {
    CssFind f = {NULL, 0, &c->walk};
    for (int i = c->bucket[bucket]; i >= 0; i = c->entries[i].next) {
        const Entry *e = &c->entries[i];
        const CssSelector *s = e->rule->sel;
        if (s->key != key || !css_match(s, n, &f)) continue;
        Match m = {e->rule->block, s->spec, i, e->origin, s->pseudo, c->layers[e->layer].rank};
        K_PUSH(c->m, c->nm, c->cm, m);
    }
}

static int before(const Match *a, const Match *b) {
    if (a->origin != b->origin) return a->origin < b->origin;
    if (a->layer != b->layer) return a->layer < b->layer;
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
    int at; /* index of its block */
} Winner;

/* The blocks that apply to an element, weakest first. */
typedef struct Blocks {
    const CssBlock *v[256];
    int layer[256];
    int n, author; /* the first one that is not ours */
    int flow;      /* direction + 2 * writing mode + 1, once somebody asks */
} Blocks;

static int resets(int id) { /* by `all` */
    return css_props[id].offset != offsetof(Style, direction) && css_props[id].offset != offsetof(Style, unicode_bidi);
}

static void custom(CssCtx *cx, const CssDecl *d) {
    CssVar *v = k_arena_alloc(cx->arena, sizeof(*v));
    v->name = d->name;
    v->v = d->v;
    v->n = d->n;
    if (d->n == 1 && css_is(d->v, "initial")) v->n = 0;
    if (d->n == 1 && (css_is(d->v, "inherit") || css_is(d->v, "unset") || css_is(d->v, "revert"))) {
        const CssVar *p = cx->parent->vars;
        while (p && strcmp(p->name, d->name)) p = p->next;
        v->v = p ? p->v : NULL;
        v->n = p ? p->n : 0;
    }
    v->next = cx->style->vars;
    cx->style->vars = v;
}

/* A property that turns with the text, as the physical one it means here. */
static int physical(const CssCtx *cx, Blocks *l, int id) {
    if (!(id & CSS_LOGICAL)) return id;
    if (!l->flow) {
        static const char *const names[2] = {"direction", "writing-mode"};
        u8 v[2] = {cx->parent->direction, cx->parent->writing_mode};
        for (int k = 0; k < 2; k++) {
            int prop = css_prop_find(names[k]);
            CssCtx own = *cx;
            for (int imp = 0; imp < 2; imp++)
                for (int i = 0; i < l->n; i++)
                    for (int j = 0; j < l->v[i]->n; j++) {
                        const CssDecl *d = &l->v[i]->v[j];
                        if (d->prop == prop && d->important == imp && d->n == 1) css_props[prop].parse(&own, d->v, 1, css_props[prop].arg, &v[k]);
                    }
        }
        l->flow = v[0] + 2 * v[1] + 1;
    }
    return css_prop_turn(id & ~CSS_LOGICAL, (l->flow - 1) & 1, (l->flow - 1) >> 1);
}

static void run_block(CssCtx *cx, Blocks *l, int at, int important, Winner *win) {
    const CssBlock *b = l->v[at];
    for (int i = 0; i < b->n; i++) {
        const CssDecl *d = &b->v[i];
        if (d->important != important) continue;
        Winner w = {d, at};
        if (d->prop == CSS_CUSTOM) {
            custom(cx, d);
        } else if (d->prop == CSS_ALL) {
            for (int j = 0; j < css_prop_count; j++)
                if (resets(j)) win[j] = w;
        } else if (d->prop >= CSS_SHORTHAND) {
            u16 ids[CSS_MAX_LONGHANDS];
            int k = css_shorthand_props(d->prop, ids);
            for (int j = 0; j < k; j++) win[physical(cx, l, ids[j])] = w;
        } else {
            win[physical(cx, l, d->prop)] = w;
        }
    }
}

static int declares(const CssCtx *cx, Blocks *l, const CssDecl *d, int id) {
    u16 ids[CSS_MAX_LONGHANDS];
    if (d->prop < CSS_SHORTHAND && physical(cx, l, d->prop) == id) return 1;
    if (d->prop == CSS_ALL) return resets(id);
    if (d->prop < CSS_SHORTHAND || d->prop == CSS_CUSTOM) return 0;
    for (int k = css_shorthand_props(d->prop, ids); k > 0; k--)
        if (physical(cx, l, ids[k - 1]) == id) return 1;
    return 0;
}

/* revert and revert-layer: what would have won without our side or this layer. */
static Winner roll_back(const CssCtx *cx, Blocks *l, int id, Winner w) {
    while (w.d && w.d->n == 1 && (css_is(w.d->v, "revert") || css_is(w.d->v, "revert-layer"))) {
        int i = w.at < l->author || css_is(w.d->v, "revert") ? (w.at < l->author ? 0 : l->author) : w.at;
        while (i > l->author && l->layer[i - 1] == l->layer[w.at]) i--;
        const CssDecl *found = NULL;
        while (i-- > 0 && !found)
            for (int k = l->v[i]->n; k-- > 0 && !found;)
                if (!l->v[i]->v[k].important && declares(cx, l, &l->v[i]->v[k], id)) found = &l->v[i]->v[k];
        w.d = found;
        w.at = i + 1;
    }
    return w;
}

static void unset(CssCtx *cx, int id, int use_parent) {
    const CssProp *p = &css_props[id];
    const Style *from = use_parent ? cx->parent : css_initial_style();
    memcpy((char *)cx->style + p->offset, (const char *)from + p->offset, p->size);
    if (id == 1 && !use_parent) cx->style->color.v = cx->view->fg;
    if (id == 0 && !use_parent) cx->style->font_size = 16 * cx->view->font_scale;
}

static void apply(CssCascade *c, CssCtx *cx, Blocks *l, int id, const Winner *w, int author) {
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
                if (physical(cx, l, part[i].prop) != id) continue;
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
        if (css_is(t, "unset")) {
            unset(cx, id, css_prop_inherited(id));
            return;
        }
    }
    union { double align; void *ptr; char bytes[256]; } tmp;
    memset(&tmp, 0, sizeof(tmp));
    cx->author = author;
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

static void finish(Style *s, const Style *parent) {
    if (s->color.current) s->color = parent->color;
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

static void add_block(Blocks *l, const CssBlock *b, int layer) {
    l->v[l->n] = b;
    l->layer[l->n++] = layer;
}

/* `hints` and `inl` may be NULL. */
static Style *compute(CssCascade *c, const Style *parent, int kind, int pseudo, const CssBlock *hints, const CssBlock *inl) {
    Blocks l;
    const CssBlock **list = l.v;
    l.n = l.flow = 0;
    for (int i = 0; i < c->nm && l.n < 252; i++)
        if (c->m[i].pseudo == pseudo && c->m[i].origin == 0) add_block(&l, c->m[i].block, 0);
    l.author = l.n;
    if (hints) add_block(&l, hints, -1);
    int from = c->nm; /* with too many rules keep the strongest */
    for (int room = 254 - l.n; from && room; from--)
        if (c->m[from - 1].pseudo == pseudo && c->m[from - 1].origin) room--;
    for (int i = from; i < c->nm; i++)
        if (c->m[i].pseudo == pseudo && c->m[i].origin) add_block(&l, c->m[i].block, c->m[i].layer);
    if (inl) add_block(&l, inl, 1 << 30);
    int k = l.n;

    u64 h = k_hash(list, (size_t)k * sizeof(*list), (u64)(size_t)parent + (u64)kind);
    Shared **slot = &c->shared[h % 1024];
    for (Shared *s = *slot; s; s = s->next)
        if (s->parent == parent && s->kind == kind && s->n == k && !memcmp(s->blocks, list, (size_t)k * sizeof(*list))) return s->style;

    Style *s = k_arena_alloc(c->a, sizeof(*s));
    start_style(c, s, parent);
    Winner win[MAX_PROPS];
    memset(win, 0, sizeof(win));
    CssCtx cx = {c->a, parent, s, c->view, c->root_size, 0, 0, 0};
    for (int i = 0; i < k; i++) run_block(&cx, &l, i, 0, win);
    /* among the important ones the first layer wins, but style="" always does */
    int loose = k - (inl != NULL);
    for (int end = loose, start; end > l.author; end = start) {
        for (start = end - 1; start > l.author && l.layer[start - 1] == l.layer[end - 1];) start--;
        for (int i = start; i < end; i++) run_block(&cx, &l, i, 1, win);
    }
    if (inl) run_block(&cx, &l, loose, 1, win);
    for (int i = 0; i < l.author; i++) run_block(&cx, &l, i, 1, win);
    for (int i = 0; i < css_prop_count; i++) {
        if (!win[i].d) continue;
        Winner w = roll_back(&cx, &l, i, win[i]);
        if (w.d) apply(c, &cx, &l, i, &w, w.at >= l.author);
        else unset(&cx, i, css_prop_inherited(i));
    }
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
    s->orient = parent->orient; /* no sides to rename */
    return s;
}

/* ---- drawings that bring their own ground ---- */

static int covers(const WebNode *rect, const char *side, float whole) {
    const char *s = web_attr(rect, side);
    float v = s ? (float)atof(s) : 0;
    return s && (strchr(s, '%') ? v >= 98 : whole > 0 && v >= whole * 0.98f);
}

/* The four straight sides of a path, as big as w by h. */
static int path_covers(const char *d, float w, float h) {
    KPath p = {0};
    float area = 0;
    int ok = d && w > 0 && h > 0 && k_path_svg(&p, d) && p.npts >= 4 && p.npts <= 6;
    for (int i = 1; i < p.nverbs && ok; i++) ok = p.verbs[i] == K_LINE || (p.verbs[i] == K_CLOSE && i == p.nverbs - 1);
    for (int i = 0; i < p.npts && ok; i++) {
        KPt a = p.pts[i], b = p.pts[(i + 1) % p.npts];
        area += (a.x * b.y - b.x * a.y) / 2;
    }
    k_path_free(&p);
    return ok && fabsf(area) >= w * h * 0.96f;
}

static Style *node_style(CssCascade *c, const WebNode *n, const Style *parent, KBuf *hints) {
    match_all(c, n);
    hints->len = 0;
    web_hints(n, hints);
    CssBlock *h = hints->len ? intern(c, (char *)hints->data, hints->len) : NULL, *inl = NULL;
    const char *st = web_attr(n, "style");
    if (st && *st) inl = intern(c, st, strlen(st));
    return compute(c, parent, node_kind(n), 0, h, inl);
}

/* A dark page mirrors the author's colours, which is right for ink on paper and
 * wrong for a picture: a cover, a map. An <svg> is one when the first thing it
 * draws is a coloured rectangle as big as itself. White ones are paper. Its
 * colour may come from anywhere, so it is asked to the cascade: c->view is the
 * light one here. Names of attributes are in lower case in the tree. */
static int own_ground(CssCascade *c, const WebNode *svg, const Style *parent, KBuf *hints) {
    float w = 0, h = 0;
    const char *box = web_attr(svg, "viewbox"), *sw = web_attr(svg, "width"), *sh = web_attr(svg, "height");
    if (!box || sscanf(box, "%*f%*[ ,]%*f%*[ ,]%f%*[ ,]%f", &w, &h) != 2) w = sw ? (float)atof(sw) : 0, h = sh ? (float)atof(sh) : 0;
    const WebNode *n = svg->first, *g = svg;
    while (n) {
        if (n->name && !strcmp(n->name, "g") && n->first && !web_attr(n, "transform")) g = n, n = n->first;
        else if (!n->name || !strcmp(n->name, "title") || !strcmp(n->name, "desc") || !strcmp(n->name, "defs") || !strcmp(n->name, "metadata") || !strcmp(n->name, "style")) n = n->next;
        else break;
    }
    if (!n || web_attr(n, "transform")) return 0;
    if (strcmp(n->name, "rect") ? strcmp(n->name, "path") || !path_covers(web_attr(n, "d"), w, h) : !covers(n, "width", w) || !covers(n, "height", h)) return 0;
    const WebNode *up[16];
    int k = 0;
    for (; g != svg && k < K_COUNT(up); g = g->parent) up[k++] = g;
    if (g != svg) return 0;
    const Style *s = node_style(c, svg, parent, hints);
    while (k > 0) {
        s = node_style(c, up[--k], s, hints);
        if (s->opacity < 1) return 0;
    }
    s = node_style(c, n, s, hints);
    u32 v = s->fill.color.current ? s->color.v : s->fill.color.v;
    if (s->fill.none || s->fill.url || s->opacity < 1 || s->fill_opacity < 1 || s->display == DISP_NONE || v >> 24 != 255) return 0;
    return K_MIN(v >> 16 & 255, K_MIN(v >> 8 & 255, v & 255)) < 225;
}

void css_cascade_run(CssCascade *c, WebNode *root, const char *base_url) {
    rank_layers(c, 0, 0);
    memset(c->shared, 0, sizeof(c->shared));
    c->walk = 20000000;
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
    const WebView *page = c->view;
    WebView lit = *page; /* for what keeps its colours */
    lit.dark = 0;
    const WebNode *drawing = NULL, *after = NULL;
    for (WebNode *n = root; n;) {
        if (drawing && n == after) drawing = NULL, c->view = page;
        if (!n->name) {
            n = web_next_node(n, root);
            continue;
        }
        const Style *parent = n->parent ? n->parent->style : base;
        if (page->dark && !drawing && !strcmp(n->name, "svg")) {
            /* a parent of its own, so that nothing is shared with the rest */
            Style *p = memcpy(k_arena_alloc(c->a, sizeof(*p)), parent, sizeof(*p));
            p->color.v = p->fill.color.v = 0xFF000000;
            c->view = &lit;
            if (own_ground(c, n, p, &hints)) parent = p, drawing = n, after = web_skip_node(n, root);
            else c->view = page;
        }
        n->pseudo = NULL;
        n->style = node_style(c, n, parent, &hints);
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
    c->view = page;
    k_buf_free(&hints);
}
