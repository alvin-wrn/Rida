/*
 * From elements to boxes: anonymous boxes, generated content, counters, list
 * markers, tables put in shape, ruby pairs, first letters.
 *
 * The recursion follows the document, whose depth the parser limits.
 */
#include "web/layout/counters.h"
#include "web/layout/math.h"
#include "web/paint/paint.h"
#include "web/svg/svg.h"
#include "web/text/unicode.h"

typedef struct Counter {
    const char *name;
    int value;
    const WebNode *scope; /* gone when this element ends */
} Counter;

/* Inline elements open around the insertion point. When a block interrupts
 * them they are closed, and opened again if more inline content follows. */
typedef struct Chain {
    struct Chain *up;
    Box *cur, *latest;
    Style *style;
    WebNode *node;
} Chain;

typedef struct Flow {
    Box *block;       /* container being filled */
    Box *line;        /* anonymous block collecting inline content, or NULL */
    Chain *chain;
    Box *table;       /* anonymous table collecting stray rows and cells */
} Flow;

typedef struct Build {
    WebDoc *d;
    Counter *counters;
    int ncounters, ccounters;
    int quotes;
    Box *cb, *sc;     /* containing block of absolute boxes; stacking context */
    const WebNode *link;
    int images;
    int orient, turns; /* how boxes are being laid out, and how many times that changed */
    int fresh;         /* the next box is all that its contents know of the page */
    struct { const Style *from; Style *style; u8 display; } anon[64];
    MathLook looks[MATH_LOOKS];
} Build;

static void children(Build *b, Flow *f, WebNode *n);
static void element(Build *b, Flow *f, WebNode *n);
static Box *make(Build *b, WebNode *n, Style *s);
static void place(Build *b, Flow *f, Box *x);

/* ---- boxes ------------------------------------------------------------------- */

static Box *new_box(Build *b, BoxType type, Style *s, WebNode *n) {
    Box *x = k_arena_alloc(&b->d->arena, sizeof(*x));
    x->type = (u8)type;
    x->style = s->orient == b->orient ? s : web_oriented(&b->d->arena, s, b->orient);
    x->node = n;
    x->link = b->link;
    if (type != BOX_TEXT && n && !n->box) n->box = x;
    return x;
}

static void append(Box *parent, Box *c) {
    c->parent = parent;
    c->prev = parent->last;
    if (parent->last) parent->last->next = c;
    else parent->first = c;
    parent->last = c;
}

static Style *anon_style(Build *b, const Style *from, u8 display) {
    size_t i = (((size_t)from >> 5) + display) % K_COUNT(b->anon); /* unsigned: addresses use all their bits */
    if (b->anon[i].from != from || b->anon[i].display != display) {
        b->anon[i].from = from;
        b->anon[i].display = display;
        b->anon[i].style = css_anonymous_style(&b->d->arena, from, display);
    }
    return b->anon[i].style;
}

static Box *anon_box(Build *b, BoxType type, const Box *like, u8 display) {
    Box *x = new_box(b, type, anon_style(b, like->style, display), like->node);
    x->anon = 1;
    return x;
}

static Box *open_line(Build *b, Flow *f) {
    if (!f->line) {
        f->line = anon_box(b, BOX_BLOCK, f->block, DISP_BLOCK);
        f->line->lines = 1;
        append(f->block, f->line);
        f->table = NULL;
    }
    return f->line;
}

static Box *chain_box(Build *b, Flow *f, Chain *c) {
    if (!c->cur) {
        Box *up = c->up ? chain_box(b, f, c->up) : open_line(b, f);
        c->cur = new_box(b, BOX_INLINE, c->style, c->node);
        if (c->latest) {
            c->latest->split = 1;
            c->cur->cont = 1;
        }
        c->latest = c->cur;
        append(up, c->cur);
    }
    return c->cur;
}

static void add_inline(Build *b, Flow *f, Box *x) { append(f->chain ? chain_box(b, f, f->chain) : open_line(b, f), x); }

static void add_block(Flow *f, Box *x) {
    f->line = NULL;
    f->table = NULL;
    for (Chain *c = f->chain; c; c = c->up) c->cur = NULL;
    append(f->block, x);
}

/* A container whose only child is a line collector holds the lines itself. */
static void finish_flow(Flow *f) {
    Box *b = f->block, *l = b->first;
    if (!l || l != b->last || !l->anon || !l->lines) return;
    b->first = l->first;
    b->last = l->last;
    for (Box *c = b->first; c; c = c->next) c->parent = b;
    b->lines = 1;
    b->has_content = l->has_content;
}

static int is_blank(const char *s, u32 n) {
    for (u32 i = 0; i < n; i++)
        if (s[i] != ' ' && s[i] != '\n' && s[i] != '\t' && s[i] != '\r' && s[i] != '\f') return 0;
    return 1;
}

static int collapses(const Style *s) {
    return s->white_space == WS_NORMAL || s->white_space == WS_NOWRAP || s->white_space == WS_PRE_LINE;
}

static void add_text(Build *b, Flow *f, const char *s, u32 len, Style *st, WebNode *n) {
    if (!len) return;
    int blank = is_blank(s, len) && collapses(st);
    if (blank && !f->line) return;
    Box *t = new_box(b, BOX_TEXT, st, n);
    t->text = s;
    t->text_len = len;
    add_inline(b, f, t);
    if (!blank) {
        f->line->has_content = 1;
        b->d->text_size += (int)K_MIN(len, 100000u);
    }
}

static void add_copy(Build *b, Flow *f, const KBuf *t, Style *st, WebNode *n) {
    if (t->len) add_text(b, f, k_arena_strndup(&b->d->arena, (char *)t->data, t->len), (u32)t->len, st, n);
}

static Style *flow_style(const Flow *f) { return f->chain ? f->chain->style : f->block->style; }

/* ---- counters and generated content --------------------------------------------- */

static Counter *find_counter(Build *b, const char *name) {
    for (int i = b->ncounters; i-- > 0;)
        if (!strcmp(b->counters[i].name, name)) return &b->counters[i];
    return NULL;
}

static void reset_counter(Build *b, const WebNode *n, const char *name, int value) {
    Counter *c = find_counter(b, name);
    if (c && c->scope == n->parent) { /* made by a sibling: starts again */
        c->value = value;
        return;
    }
    Counter k = {name, value, n->parent};
    K_PUSH(b->counters, b->ncounters, b->ccounters, k);
}

static void run_counters(Build *b, const WebNode *n, const Style *s) {
    const CssCounter *v = s->counter_reset.v;
    for (int i = 0; i < s->counter_reset.n; i++) {
        int value = v[i].value;
        const char *start = n->tag == TAG_ol && !strcmp(v[i].name, "list-item") ? web_attr(n, "start") : NULL;
        if (start) value = (int)K_CLAMP(k_strtod(start, NULL), -1e9, 1e9) - 1;
        reset_counter(b, n, v[i].name, value);
    }
    v = s->counter_increment.v;
    for (int i = 0; i < s->counter_increment.n; i++) {
        Counter *c = find_counter(b, v[i].name);
        if (!c) {
            reset_counter(b, n, v[i].name, 0);
            c = find_counter(b, v[i].name);
        }
        c->value = (int)K_CLAMP((i64)c->value + v[i].value, -2000000000, 2000000000);
        const char *value = n->tag == TAG_li && !strcmp(v[i].name, "list-item") ? web_attr(n, "value") : NULL;
        if (value) c->value = (int)K_CLAMP(k_strtod(value, NULL), -1e9, 1e9);
    }
    v = s->counter_set.v;
    for (int i = 0; i < s->counter_set.n; i++) {
        Counter *c = find_counter(b, v[i].name);
        if (c) c->value = v[i].value;
        else reset_counter(b, n, v[i].name, v[i].value);
    }
}

static void end_scope(Build *b, const WebNode *n) {
    while (b->ncounters && b->counters[b->ncounters - 1].scope == n) b->ncounters--;
}

static const char *quote(Build *b, const Style *s, const WebNode *n, int close) {
    static const char *const en[] = {"\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\x98", "\xE2\x80\x99"};
    static const char *const ja[] = {"\xE3\x80\x8C", "\xE3\x80\x8D", "\xE3\x80\x8E", "\xE3\x80\x8F"};
    static const char *const fr[] = {"\xC2\xAB\xC2\xA0", "\xC2\xA0\xC2\xBB", "\xE2\x80\x9C", "\xE2\x80\x9D"};
    static const char *const es[] = {"\xC2\xAB", "\xC2\xBB", "\xE2\x80\x9C", "\xE2\x80\x9D"};
    static const char *const de[] = {"\xE2\x80\x9E", "\xE2\x80\x9C", "\xE2\x80\x9A", "\xE2\x80\x98"};
    if (close && b->quotes) b->quotes--;
    int level = close ? b->quotes : b->quotes++;
    if (s->quotes.n == 0) return "";
    if (s->quotes.n > 0) return ((const char *const *)s->quotes.v)[K_MIN(level, s->quotes.n / 2 - 1) * 2 + close];
    const char *lang = NULL;
    for (; n && !lang; n = n->parent) lang = web_attr(n, "lang");
    const char *const *q = !lang ? en : !k_strnicmp(lang, "ja", 2) ? ja : !k_strnicmp(lang, "fr", 2) ? fr
                         : !k_strnicmp(lang, "es", 2) || !k_strnicmp(lang, "it", 2) || !k_strnicmp(lang, "ru", 2) ? es
                         : !k_strnicmp(lang, "de", 2) ? de : en;
    return q[(level & 1) * 2 + close];
}

static Replaced *replaced(Build *b, int kind, const char *url) {
    Replaced *r = k_arena_alloc(&b->d->arena, sizeof(*r));
    const WebView *v = &b->d->view;
    r->kind = (u8)kind;
    r->url = url;
    /* leaves room for the margins of the page: a chapter that is only a cover
     * then fits in one screen */
    if (!v->fixed && v->page_height <= 0 && v->height > 0 && !b->orient) r->cap = K_MAX(v->height - 2 * v->margin_y - 8, v->height / 2);
    return r;
}

/* Pictures stay upright on a page laid out sideways: for layout, their sides swap. */
static void turn(const Build *b, Replaced *r) {
    if (!b->orient) return;
    float w = r->w;
    r->w = r->h;
    r->h = w;
    if (r->ratio > 0) r->ratio = 1 / r->ratio;
}

/* Reads the size of a picture; 0 if there is none. */
static int probe(Build *b, const char *url, float *w, float *h) {
    if (!b->d->is_image) return web_env_image_size(b->d->env, url, w, h);
    /* An SVG used as a picture only gets bitmaps: it could name itself. */
    size_t n;
    int iw = 0, ih = 0;
    u8 *d = web_env_load(b->d->env, url, &n);
    int ok = d && k_image_probe(d, n, &iw, &ih);
    k_free(d);
    *w = (float)iw;
    *h = (float)ih;
    return ok;
}

static Box *image_box(Build *b, WebNode *n, Style *s, const char *url) {
    float w, h;
    if (!url || !*url || !probe(b, url, &w, &h)) return NULL;
    Box *x = new_box(b, BOX_REPLACED, s, n);
    x->repl = replaced(b, REPL_IMAGE, url);
    x->repl->w = w;
    x->repl->h = h;
    x->repl->ratio = w / h;
    turn(b, x->repl);
    b->images++;
    return x;
}

/* Puts the value of `content` in the flow. */
static void generated(Build *b, Flow *f, WebNode *n, Style *s) {
    const CssContent *c = s->content.v;
    KBuf t = {0};
    for (int i = 0; i < s->content.n; i++) {
        const char *v;
        switch (c[i].kind) {
        case CONTENT_STRING: k_buf_str(&t, c[i].s); break;
        case CONTENT_ATTR: if ((v = web_attr(n, c[i].s)) != NULL) k_buf_str(&t, v); break;
        case CONTENT_COUNTER: {
            Counter *k = find_counter(b, c[i].s);
            web_counter_typed(&t, k ? k->value : 0, &c[i].list, &b->d->counter_styles);
            break;
        }
        case CONTENT_COUNTERS:
            for (int k = 0, any = 0; k < b->ncounters; k++) {
                if (strcmp(b->counters[k].name, c[i].s)) continue;
                if (any++) k_buf_str(&t, c[i].sep);
                web_counter_typed(&t, b->counters[k].value, &c[i].list, &b->d->counter_styles);
            }
            break;
        case CONTENT_OPEN_QUOTE: k_buf_str(&t, quote(b, s, n, 0)); break;
        case CONTENT_CLOSE_QUOTE: k_buf_str(&t, quote(b, s, n, 1)); break;
        case CONTENT_IMAGE: {
            add_copy(b, f, &t, flow_style(f), n);
            t.len = 0;
            Box *im = image_box(b, n, anon_style(b, s, DISP_INLINE), c[i].s);
            if (im) place(b, f, im);
            break;
        }
        }
    }
    add_copy(b, f, &t, flow_style(f), n);
    k_buf_free(&t);
}

/* ---- positioning and stacking ----------------------------------------------------- */

typedef struct Saved { Box *cb, *sc; } Saved;

static Saved enter(Build *b, Box *x) {
    const Style *s = x->style;
    Saved old = {b->cb, b->sc};
    int fixed = s->position == POS_FIXED;
    if (b->fresh) {
        b->fresh = 0;
        x->positioned = x->stacking = 1;
        b->cb = b->sc = x;
        return old;
    }
    x->positioned = s->position != POS_STATIC && s->position != POS_FOOTNOTE;
    x->abs = s->position == POS_ABSOLUTE || fixed;
    x->flt = s->flt;
    x->stacking = (x->positioned && !s->z_index.is_auto) || s->transform.n || web_has_effect(s);
    if (x->abs) {
        Box *cb = fixed && !b->turns ? b->d->root_box : b->cb;
        if (cb->type == BOX_INLINE) {
            K_PUSH(b->d->inline_abs, b->d->ninline_abs, b->d->cinline_abs, x);
        } else {
            x->abs_next = cb->abs_list;
            cb->abs_list = x;
        }
    }
    if (x->positioned || x->stacking) K_PUSH(b->sc->layers, b->sc->nlayers, b->sc->clayers, x);
    if (x->positioned || s->transform.n) b->cb = x;
    if (x->stacking) b->sc = x;
    return old;
}

static void leave(Build *b, Saved s) {
    b->cb = s.cb;
    b->sc = s.sc;
}

/* ---- replaced elements --------------------------------------------------------------- */

static const char *first_of_srcset(Build *b, const char *s) {
    if (!s) return NULL;
    while (*s == ' ' || *s == '\n' || *s == ',') s++;
    size_t n = strcspn(s, " ,\n\t");
    return n ? k_arena_strndup(&b->d->arena, s, n) : NULL;
}

static const char *absolute(Build *b, const char *ref) {
    if (!ref || !*ref) return NULL;
    if (!k_strnicmp(ref, "data:", 5)) return ref;
    char *u = web_url_resolve(b->d->url, ref);
    const char *r = k_arena_strdup(&b->d->arena, u);
    k_free(u);
    return r;
}

static Box *replaced_element(Build *b, WebNode *n, Style *s) {
    const char *url = NULL;
    Box *x;
    if (s->content.n == 1 && ((const CssContent *)s->content.v)->kind == CONTENT_IMAGE)
        return image_box(b, n, s, ((const CssContent *)s->content.v)->s);
    if (n->ns == WEB_NS_SVG && n->tag == TAG_svg) {
        x = new_box(b, BOX_REPLACED, s, n);
        x->repl = replaced(b, REPL_SVG, NULL);
        x->repl->svg = n;
        web_svg_size(n, &x->repl->w, &x->repl->h, &x->repl->ratio);
        turn(b, x->repl);
        b->images++;
        return x;
    }
    if (n->ns) return NULL;
    switch (n->tag) {
    case TAG_img:
        url = web_attr(n, "src");
        if (!url) url = first_of_srcset(b, web_attr(n, "srcset"));
        return image_box(b, n, s, absolute(b, url));
    case TAG_input:
        if (!web_attr(n, "type") || k_stricmp(web_attr(n, "type"), "image")) return NULL;
        return image_box(b, n, s, absolute(b, web_attr(n, "src")));
    case TAG_object: return image_box(b, n, s, absolute(b, web_attr(n, "data")));
    case TAG_embed: return image_box(b, n, s, absolute(b, web_attr(n, "src")));
    case TAG_video: case TAG_audio: case TAG_canvas: case TAG_iframe: {
        float w = 0, h = 0;
        if (n->tag == TAG_canvas && !web_attr(n, "width")) return NULL; /* scripts never fill it: show the fallback */
        x = new_box(b, BOX_REPLACED, s, n);
        url = n->tag == TAG_video ? absolute(b, web_attr(n, "poster")) : NULL;
        if (url && !probe(b, url, &w, &h)) url = NULL;
        x->repl = replaced(b, REPL_PLACEHOLDER, url);
        x->repl->w = w ? w : 300;
        x->repl->h = h ? h : 150;
        x->repl->ratio = x->repl->w / x->repl->h;
        turn(b, x->repl);
        return x;
    }
    }
    return NULL;
}

/* ---- tables -------------------------------------------------------------------------------- */

typedef struct TableBuild {
    Box *table, *group, *row;
    Box *cell;        /* anonymous cell collecting loose content */
    Flow flow;        /* inside that cell */
} TableBuild;

static void close_cell(TableBuild *t) {
    if (t->cell) finish_flow(&t->flow);
    t->cell = NULL;
}

static void close_row(TableBuild *t) {
    close_cell(t);
    t->row = NULL;
}

static Box *need_group(Build *b, TableBuild *t) {
    if (!t->group) append(t->table, t->group = anon_box(b, BOX_ROW_GROUP, t->table, DISP_ROW_GROUP));
    return t->group;
}

static Box *need_row(Build *b, TableBuild *t) {
    need_group(b, t);
    if (!t->row) append(t->group, t->row = anon_box(b, BOX_ROW, t->group, DISP_ROW));
    return t->row;
}

static void setup_cell(Build *b, Box *c) {
    const WebNode *n = c->node;
    const char *v;
    c->bfc = 1;
    c->cell = k_arena_alloc(&b->d->arena, sizeof(*c->cell));
    c->cell->rowspan = c->cell->colspan = 1;
    if (c->anon) return;
    if ((v = web_attr(n, "colspan")) != NULL) c->cell->colspan = (int)K_CLAMP(k_strtod(v, NULL), 1, 1000);
    if ((v = web_attr(n, "rowspan")) != NULL) c->cell->rowspan = (int)K_CLAMP(k_strtod(v, NULL), 0, 65534); /* 0 = to the end */
}

static void need_cell(Build *b, TableBuild *t) {
    if (t->cell) return;
    append(need_row(b, t), t->cell = anon_box(b, BOX_CELL, t->table, DISP_CELL));
    setup_cell(b, t->cell);
    memset(&t->flow, 0, sizeof(t->flow));
    t->flow.block = t->cell;
}

static void add_column(Table *t, const WebNode *n) {
    const char *v = web_attr(n, "span");
    if (t->ncolumns >= 256) return;
    t->columns[t->ncolumns].style = n->style;
    t->columns[t->ncolumns++].span = v ? (int)K_CLAMP(k_strtod(v, NULL), 1, 1000) : 1;
}

static void table_children(Build *b, TableBuild *t, WebNode *n);

static void table_element(Build *b, TableBuild *t, WebNode *n) {
    Style *s = n->style;
    Saved old;
    if (!s || s->display == DISP_NONE) return;
    int d = s->display;
    if (d == DISP_CONTENTS) {
        table_children(b, t, n);
    } else if (d == DISP_CAPTION) {
        Box *c = make(b, n, s), **at = &t->table->table->captions;
        c->bfc = 1;
        c->parent = t->table;
        while (*at) at = &(*at)->next;
        *at = c;
    } else if (d == DISP_COLUMN || d == DISP_COLUMN_GROUP) {
        Table *tb = t->table->table;
        if (!tb->columns) tb->columns = k_arena_alloc(&b->d->arena, 256 * sizeof(Column));
        int before = tb->ncolumns;
        for (const WebNode *c = n->first; c && d == DISP_COLUMN_GROUP; c = c->next)
            if (c->name && c->style && c->style->display == DISP_COLUMN) add_column(tb, c);
        if (tb->ncolumns == before) add_column(tb, n);
    } else if (d == DISP_ROW_GROUP || d == DISP_HEADER_GROUP || d == DISP_FOOTER_GROUP) {
        run_counters(b, n, s);
        close_row(t);
        append(t->table, t->group = new_box(b, BOX_ROW_GROUP, s, n));
        old = enter(b, t->group);
        table_children(b, t, n);
        leave(b, old);
        close_row(t);
        t->group = NULL;
        end_scope(b, n);
    } else if (d == DISP_ROW) {
        run_counters(b, n, s);
        close_row(t);
        need_group(b, t);
        append(t->group, t->row = new_box(b, BOX_ROW, s, n));
        old = enter(b, t->row);
        table_children(b, t, n);
        leave(b, old);
        close_row(t);
        end_scope(b, n);
    } else if (d == DISP_CELL) {
        run_counters(b, n, s);
        close_cell(t);
        append(need_row(b, t), make(b, n, s));
        end_scope(b, n);
    } else {
        need_cell(b, t);
        element(b, &t->flow, n);
    }
}

static void table_children(Build *b, TableBuild *t, WebNode *n) {
    for (WebNode *c = n->first; c; c = c->next) {
        if (c->name) {
            table_element(b, t, c);
        } else if (!is_blank(c->text, c->text_len) || t->cell) {
            need_cell(b, t);
            add_text(b, &t->flow, c->text, c->text_len, t->cell->style, n);
        }
    }
}

/* A row, cell or caption without a table around it gets one, shared with the
 * siblings that follow. */
static void stray_table_part(Build *b, Flow *f, WebNode *n) {
    TableBuild t;
    memset(&t, 0, sizeof(t));
    if (!f->table) {
        Box *x = anon_box(b, BOX_TABLE, f->block, DISP_TABLE);
        x->table = k_arena_alloc(&b->d->arena, sizeof(Table));
        x->bfc = 1;
        add_block(f, x);
        f->table = x;
    }
    t.table = f->table;
    t.group = t.table->last;
    if (t.group && !t.group->anon) t.group = NULL;
    if (t.group && n->style->display == DISP_CELL && t.group->last && t.group->last->anon) t.row = t.group->last;
    table_element(b, &t, n);
    close_row(&t);
}

/* ---- ruby --------------------------------------------------------------------------------------- */

static Box *ruby_pair(Build *b, Flow *f, WebNode *ruby, Box *base, Box *note) {
    Box *r = new_box(b, BOX_RUBY, anon_style(b, base->style, DISP_INLINE), ruby);
    r->atomic = r->bfc = 1;
    append(r, base);
    if (note) append(r, note);
    add_inline(b, f, r);
    f->line->has_content = 1;
    return r;
}

static void ruby(Build *b, Flow *f, WebNode *n);

/* With <rtc>: all that comes before it is the base of a second annotation, on
 * the side that the first ones leave free. */
static int double_ruby(Build *b, Flow *f, WebNode *n) {
    WebNode *rtc = n->first;
    int first = 0;
    while (rtc && !(rtc->name && rtc->style && rtc->style->display == DISP_RUBY_TEXT_CONTAINER)) {
        first |= rtc->name && rtc->style && rtc->style->display == DISP_RUBY_TEXT;
        rtc = rtc->next;
    }
    if (!rtc || rtc == n->first) return 0;
    Box *box[2];
    WebNode *end = rtc->prev, *cut = end->next, *before = k_arena_alloc(&b->d->arena, sizeof(*before));
    *before = *n;
    for (int i = 0; i < 2; i++) {
        Flow in = {0};
        int size = b->d->text_size;
        in.block = box[i] = i ? new_box(b, BOX_BLOCK, rtc->style, rtc) : new_box(b, BOX_BLOCK, anon_style(b, n->style, DISP_BLOCK), n);
        box[i]->bfc = 1;
        box[0]->anon = 1;
        if (i) {
            children(b, &in, rtc);
            b->d->text_size = size;
        } else {
            end->next = NULL; /* just for a moment: the list ends before it */
            ruby(b, &in, before);
            end->next = cut;
        }
        finish_flow(&in);
    }
    ruby_pair(b, f, n, box[0], box[1])->flip = (u8)first;
    return 1;
}

static void ruby(Build *b, Flow *f, WebNode *n) {
    if (double_ruby(b, f, n)) return;
    Box *bases[16];
    Flow flow[16];
    int nb = 0, open = 0, used = 0;
    Style *st = anon_style(b, n->style, DISP_BLOCK);
    for (WebNode *c = n->first; c; c = c->next) {
        int d = c->name && c->style ? c->style->display : DISP_INLINE;
        if (c->name && (!c->style || d == DISP_NONE)) continue;
        if (d == DISP_RUBY_TEXT_CONTAINER) continue;
        if (d == DISP_RUBY_TEXT) {
            Flow nf = {0};
            int before = b->d->text_size;
            nf.block = new_box(b, BOX_BLOCK, c->style, c);
            nf.block->bfc = 1;
            children(b, &nf, c);
            finish_flow(&nf);
            b->d->text_size = before;
            open = 0;
            if (used < nb) {
                finish_flow(&flow[used]);
                ruby_pair(b, f, n, bases[used++], nf.block);
            }
            if (used == nb) used = nb = 0;
            continue;
        }
        if (!c->name && is_blank(c->text, c->text_len) && !open) continue;
        if (!open || d == DISP_RUBY_BASE) {
            if (nb == K_COUNT(bases)) break;
            bases[nb] = new_box(b, BOX_BLOCK, st, n);
            bases[nb]->anon = bases[nb]->bfc = 1;
            memset(&flow[nb], 0, sizeof(flow[nb]));
            flow[nb].block = bases[nb];
            nb++;
            open = d != DISP_RUBY_BASE;
        }
        if (!c->name) add_text(b, &flow[nb - 1], c->text, c->text_len, st, n);
        else if (d == DISP_RUBY_BASE) children(b, &flow[nb - 1], c);
        else element(b, &flow[nb - 1], c);
    }
    for (; used < nb; used++) {
        finish_flow(&flow[used]);
        if (bases[used]->first) ruby_pair(b, f, n, bases[used], NULL);
    }
}

/* ---- first letter ---------------------------------------------------------------------------------- */

static Box *first_text(Box *b) {
    for (Box *c = b->first; c; c = c->next) {
        if (c->abs || c->flt) continue;
        if (c->type == BOX_TEXT) {
            if (is_blank(c->text, c->text_len)) continue;
            return c;
        }
        if (c->type != BOX_INLINE && !(c->type == BOX_BLOCK && !c->atomic)) return NULL;
        Box *t = first_text(c);
        if (t) return t;
        if (c->has_content) return NULL;
    }
    return NULL;
}

static void first_letter(Build *b, Box *block, Style *s) {
    Box *t = first_text(block);
    if (!t) return;
    const char *p = t->text, *end = p + t->text_len;
    while (p < end && is_blank(p, 1)) p++;
    const char *start = p, *q = p;
    int letter = 0;
    while (q < end) { /* punctuation around the letter goes with it */
        const char *at = q;
        u32 cp = k_utf8_next(&q, end);
        if (web_is_combining(cp) || web_is_punct(cp)) continue;
        if (letter || cp <= ' ') {
            q = at;
            break;
        }
        letter = 1;
    }
    if (!letter || q == start) return;
    Box *l = new_box(b, s->flt ? BOX_BLOCK : BOX_INLINE, s, t->node), *x = new_box(b, BOX_TEXT, s, t->node);
    l->link = x->link = t->link;
    l->anon = 1;
    x->text = start;
    x->text_len = (u32)(q - start);
    append(l, x);
    if (s->flt) {
        l->flt = s->flt;
        l->bfc = l->lines = l->has_content = 1;
    }
    /* in front of the rest of the text */
    l->parent = t->parent;
    l->prev = t->prev;
    l->next = t;
    if (t->prev) t->prev->next = l;
    else t->parent->first = l;
    t->prev = l;
    t->text = q;
    t->text_len = (u32)(end - q);
}

/* ---- elements ------------------------------------------------------------------------------------------ */

static int is_atomic(const Box *x) {
    switch (x->style->display) {
    case DISP_INLINE: case DISP_INLINE_BLOCK: case DISP_INLINE_TABLE: case DISP_INLINE_FLEX: case DISP_INLINE_GRID:
    case DISP_RUBY_TEXT: case DISP_RUBY_BASE: return 1;
    }
    return 0;
}

static void place(Build *b, Flow *f, Box *x) {
    if (x->abs || x->flt || x->style->position == POS_FOOTNOTE) {
        x->bfc = 1;
        if (x->style->position == POS_FOOTNOTE) x->note = 1;
        if (f->line || x->note) add_inline(b, f, x);
        else append(f->block, x);
    } else if (is_atomic(x)) {
        x->atomic = x->bfc = 1;
        add_inline(b, f, x);
        f->line->has_content = 1;
    } else {
        add_block(f, x);
    }
}

static void pseudo(Build *b, Flow *f, WebNode *n, int which);

/* Items of a flex or grid container are blocks, loose text included. */
static void items(Build *b, Box *box, WebNode *n) {
    Flow text = {0};
    for (WebNode *c = n->first; c; c = c->next) {
        if (!c->name) {
            if (is_blank(c->text, c->text_len) && !text.block) continue;
            if (!text.block) {
                text.block = anon_box(b, BOX_BLOCK, box, DISP_BLOCK);
                text.block->bfc = 1;
                append(box, text.block);
            }
            add_text(b, &text, c->text, c->text_len, text.block->style, n);
            continue;
        }
        if (!c->style || c->style->display == DISP_NONE) continue;
        if (text.block) finish_flow(&text);
        memset(&text, 0, sizeof(text));
        if (c->style->display == DISP_CONTENTS) {
            items(b, box, c);
            continue;
        }
        run_counters(b, c, c->style);
        const WebNode *link = b->link;
        if (c->tag == TAG_a && web_attr(c, "href")) b->link = c;
        Style *s = c->style;
        if (css_blockify(s->display) != s->display || s->flt) {
            s = k_arena_alloc(&b->d->arena, sizeof(*s));
            *s = *c->style;
            s->display = css_blockify(s->display);
            s->flt = FLOAT_NONE;
        }
        Box *x = make(b, c, s);
        x->bfc = 1;
        append(box, x);
        b->link = link;
        end_scope(b, c);
    }
    if (text.block) finish_flow(&text);
}

/* ---- column-span ----------------------------------------------------------------------------------------- */

static int plain_block(const Box *c) { return c->type == BOX_BLOCK && !c->abs && !c->flt && !c->atomic; }

static int holds_spanner(const Box *b, int depth) {
    if (b->bfc || b->lines || depth > WEB_MAX_NESTING) return 0;
    for (const Box *c = b->first; c; c = c->next)
        if (plain_block(c) && (c->style->column_span_all || holds_spanner(c, depth + 1))) return 1;
    return 0;
}

/* A box cut in two loses the edges at the cut. */
static Style *cut_style(Build *b, const Style *s, int side) {
    Style *o = k_arena_alloc(&b->d->arena, sizeof(*o));
    *o = *s;
    memset(&o->margin[side], 0, sizeof(CssLen));
    memset(&o->padding[side], 0, sizeof(CssLen));
    memset(&o->border_width[side], 0, sizeof(CssLen));
    o->height.kind = o->min_height.kind = L_AUTO;
    return o;
}

static void insert_after(Box *at, Box *c) {
    c->parent = at->parent;
    c->prev = at;
    c->next = at->next;
    if (at->next) at->next->prev = c;
    else at->parent->last = c;
    at->next = c;
}

/* Brings the boxes that span all columns up to be children of `x`, cutting
 * those that hold them. */
static void lift_spanners(Build *b, Box *x, int depth) {
    for (Box *c = x->first, *next; c; c = next) {
        next = c->next;
        if (!plain_block(c) || c->style->column_span_all || !holds_spanner(c, depth)) continue;
        lift_spanners(b, c, depth + 1);
        Box *piece = c;
        for (Box *k = c->first; k;) {
            Box *after = k->next;
            if (!plain_block(k) || !k->style->column_span_all) {
                k = after;
                continue;
            }
            Box *rest = new_box(b, BOX_BLOCK, cut_style(b, piece->style, 0), c->node);
            piece->style = cut_style(b, piece->style, 2);
            rest->link = c->link;
            rest->first = after;
            rest->last = after ? piece->last : NULL;
            for (Box *q = after; q; q = q->next) q->parent = rest;
            if (after) after->prev = NULL;
            piece->last = k->prev;
            if (k->prev) k->prev->next = NULL;
            else piece->first = NULL;
            insert_after(piece, k);
            insert_after(k, rest);
            piece = rest;
            k = after;
        }
    }
}

/* Columns with boxes across them become a stack: columns, box, columns... */
static void split_columns(Build *b, Box *x) {
    int any = 0;
    for (Box *c = x->first; c && !x->lines && !any; c = c->next) any = plain_block(c) && (c->style->column_span_all || holds_spanner(c, 0));
    if (!any) return;
    lift_spanners(b, x, 0);
    Box *c = x->first, *part = NULL;
    x->first = x->last = NULL;
    x->slices = NULL;
    for (Box *next; c; c = next) {
        next = c->next;
        c->next = NULL;
        if (plain_block(c) && c->style->column_span_all) {
            c->bfc = 1;
            append(x, c);
            part = NULL;
            continue;
        }
        if (!part) {
            Style *s = css_anonymous_style(&b->d->arena, x->style, DISP_BLOCK);
            s->column_count = x->style->column_count;
            s->column_width = x->style->column_width;
            s->column_fill_auto = x->style->column_fill_auto;
            s->gap[1] = x->style->gap[1];
            s->rule_width = x->style->rule_width;
            s->rule_style = x->style->rule_style;
            s->rule_color = x->style->rule_color;
            part = new_box(b, BOX_BLOCK, s, x->node);
            part->anon = part->bfc = 1;
            part->slices = k_arena_alloc(&b->d->arena, sizeof(Slices));
            append(x, part);
        }
        append(part, c);
    }
    /* what is positioned is painted by the columns it is in */
    int k = 0;
    for (int i = 0; i < x->nlayers; i++) {
        Box *l = x->layers[i], *q = l;
        while (q->parent && q->parent != x) q = q->parent;
        if (q->parent == x && q->slices && q->anon && q != l) K_PUSH(q->layers, q->nlayers, q->clayers, l);
        else x->layers[k++] = l;
    }
    x->nlayers = k;
}

static void item_pseudo(Build *b, Box *box, WebNode *n, int which) {
    Flow f = {0};
    if (!n->pseudo || !n->pseudo->v[which]) return;
    f.block = new_box(b, BOX_BLOCK, n->pseudo->v[which], n);
    f.block->anon = f.block->bfc = 1;
    run_counters(b, n, f.block->style);
    generated(b, &f, n, f.block->style);
    finish_flow(&f);
    append(box, f.block);
}

static void marker(Build *b, Flow *f, WebNode *n, Style *s) {
    KBuf t = {0};
    Counter *c = find_counter(b, "list-item");
    Style *ms = n->pseudo && n->pseudo->v[PSEUDO_MARKER] ? n->pseudo->v[PSEUDO_MARKER] : NULL;
    Box *im = NULL;
    if (!ms) {
        ms = css_anonymous_style(&b->d->arena, s, DISP_BLOCK);
        ms->text_transform = TT_NONE;
    }
    ms->white_space = WS_PRE;
    ms->text_align = TA_START;
    memset(&ms->text_indent, 0, sizeof(ms->text_indent));
    if (s->list_image.kind == IMG_URL) im = image_box(b, n, anon_style(b, ms, DISP_INLINE), s->list_image.url);
    if (ms->content.n < 0 && !im) web_marker_text(&t, c ? c->value : 0, &s->list_type, &b->d->counter_styles);
    Flow mf = {0};
    Box *m = new_box(b, BOX_BLOCK, ms, n);
    m->marker = m->bfc = m->anon = 1;
    mf.block = m;
    Flow *to = s->list_inside ? f : &mf;
    int before = b->d->text_size;
    if (im) {
        b->images--;
        place(b, to, im);
        add_text(b, to, " ", 1, ms, n);
    } else if (ms->content.n > 0) {
        generated(b, to, n, ms);
    } else {
        add_copy(b, to, &t, ms, n);
    }
    b->d->text_size = before;
    k_buf_free(&t);
    if (s->list_inside || !m->first) return;
    finish_flow(&mf);
    f->block->marker_box = m;
    m->parent = f->block;
}

static void form_text(Build *b, Flow *f, WebNode *n, Style *s) {
    const char *type = web_attr(n, "type"), *v = web_attr(n, "value");
    if (n->tag == TAG_input) {
        if (type && (!k_stricmp(type, "checkbox") || !k_stricmp(type, "radio"))) return;
        if (!v) v = type && !k_stricmp(type, "submit") ? "Submit" : web_attr(n, "placeholder");
        if (v) add_text(b, f, v, (u32)strlen(v), s, n);
        return;
    }
    WebNode *pick = NULL; /* select: the chosen option, or the first */
    for (WebNode *c = n->first; c; c = web_next_node(c, n))
        if (c->name && c->tag == TAG_option && (!pick || web_attr(c, "selected"))) pick = c;
    if (pick && pick->first && !pick->first->name) add_text(b, f, pick->first->text, pick->first->text_len, s, n);
}

/* Goes over to another direction for the contents of `outer`. */
static Saved begin_turn(Build *b, Box *outer, int orient) {
    Saved old = {b->cb, b->sc};
    outer->anon = outer->bfc = 1;
    outer->turn = (u8)web_turn_between(b->orient, orient);
    b->orient = orient;
    b->turns++;
    return old;
}

static void end_turn(Build *b, Saved old, int orient) {
    b->orient = orient;
    b->turns--;
    leave(b, old);
}

static Box *turned(Build *b, WebNode *n, const Style *s) {
    Style *in = k_arena_alloc(&b->d->arena, sizeof(*in));
    Style *out = web_outer_style(&b->d->arena, s, b->orient, in);
    Box *before = n->box, *x = new_box(b, BOX_TURN, out, n);
    int was = b->orient;
    n->box = before; /* the element is the one inside */
    Saved all = enter(b, x), old = begin_turn(b, x, s->orient);
    b->fresh = 1;
    Box *y = make(b, n, in);
    y->bfc = 1;
    append(x, y);
    end_turn(b, old, was);
    leave(b, all);
    return x;
}

/* A cell stays as it is, what turns is what it has inside. */
static Box *turned_contents(Build *b, Box *x, const Style *s, Saved *old) {
    Box *t = new_box(b, BOX_TURN, css_anonymous_style(&b->d->arena, x->style, DISP_BLOCK), x->node);
    append(x, t);
    *old = begin_turn(b, t, s->orient);
    Box *y = new_box(b, BOX_BLOCK, css_anonymous_style(&b->d->arena, s, DISP_BLOCK), x->node);
    y->anon = y->bfc = y->positioned = y->stacking = 1;
    b->cb = b->sc = y;
    append(t, y);
    return y;
}

/* A box for anything that is not a plain inline element, contents included. */
static Box *make(Build *b, WebNode *n, Style *s) {
    Box *x = replaced_element(b, n, s);
    if (x) {
        leave(b, enter(b, x));
        x->bfc = 1;
        return x;
    }
    int d = s->display, was = b->orient;
    if (s->orient != b->orient && d != DISP_CELL) return turned(b, n, s);
    BoxType type = d == DISP_TABLE || d == DISP_INLINE_TABLE ? BOX_TABLE : d == DISP_FLEX || d == DISP_INLINE_FLEX ? BOX_FLEX
                 : d == DISP_GRID || d == DISP_INLINE_GRID ? BOX_GRID : d == DISP_CELL ? BOX_CELL : BOX_BLOCK;
    x = new_box(b, type, s, n);
    Saved old = enter(b, x);
    x->bfc = type != BOX_BLOCK || x->abs || x->flt || d == DISP_FLOW_ROOT || d == DISP_INLINE_BLOCK ||
             (s->overflow_x != OVER_VISIBLE && s->overflow_x != OVER_CLIP) || n->tag == TAG_fieldset;
    if (type == BOX_TABLE) {
        TableBuild t;
        memset(&t, 0, sizeof(t));
        t.table = x;
        x->table = k_arena_alloc(&b->d->arena, sizeof(Table));
        table_children(b, &t, n);
        close_row(&t);
    } else if (type == BOX_FLEX || type == BOX_GRID) {
        item_pseudo(b, x, n, PSEUDO_BEFORE);
        items(b, x, n);
        item_pseudo(b, x, n, PSEUDO_AFTER);
    } else {
        Flow f = {0};
        f.block = x;
        Saved outside;
        if (type == BOX_CELL) setup_cell(b, x);
        if (s->orient != was) f.block = turned_contents(b, x, s, &outside);
        if (s->column_count > 1 || s->column_width.kind != L_AUTO) {
            x->slices = k_arena_alloc(&b->d->arena, sizeof(Slices));
            x->bfc = 1;
            b->sc = x; /* what is inside is painted slice by slice */
        }
        if (s->text_align == TA_CENTER_BLOCKS) x->center_blocks = 1;
        if (d == DISP_LIST_ITEM) marker(b, &f, n, s);
        pseudo(b, &f, n, PSEUDO_BEFORE);
        if (n->tag == TAG_input || n->tag == TAG_select) form_text(b, &f, n, s);
        else children(b, &f, n);
        pseudo(b, &f, n, PSEUDO_AFTER);
        finish_flow(&f);
        if (s->orient != was) end_turn(b, outside, was);
        if (n->pseudo && n->pseudo->v[PSEUDO_FIRST_LETTER]) first_letter(b, x, n->pseudo->v[PSEUDO_FIRST_LETTER]);
        if (n->pseudo && n->pseudo->v[PSEUDO_FIRST_LINE]) {
            Box *l = x;
            while (l && !l->lines) l = l->first;
            if (l) l->first_line = n->pseudo->v[PSEUDO_FIRST_LINE];
        }
        if (x->slices) split_columns(b, x);
    }
    leave(b, old);
    return x;
}

/* ---- equations ---------------------------------------------------------------------------------------------- */

static void fill_token(void *user, Box *block, WebNode *n) {
    Build *b = user;
    Flow f = {0};
    f.block = block;
    pseudo(b, &f, n, PSEUDO_BEFORE);
    children(b, &f, n);
    pseudo(b, &f, n, PSEUDO_AFTER);
    finish_flow(&f);
}

static void equation(Build *b, Flow *f, WebNode *n) {
    MathBuild m = {b->d, b->looks, b->orient, b, fill_token};
    Box *v[256];
    int k = web_math_tree(&m, n, v, K_COUNT(v));
    for (int i = 0; i < k; i++) {
        v[i]->link = b->link;
        v[i]->atomic = 1;
        v[i]->node = n;
        if (i) add_inline(b, f, new_box(b, BOX_WBR, anon_style(b, v[i]->style, DISP_INLINE), n));
        add_inline(b, f, v[i]);
    }
    f->line->has_content = 1;
}

static int has_edges(const Style *s) {
    for (int i = 0; i < 4; i++) {
        if (s->border_width[i].v > 0) return 1;
        if (i & 1 && (s->padding[i].v != 0 || s->padding[i].pct != 0 || s->margin[i].v != 0 || s->margin[i].pct != 0)) return 1;
    }
    return 0;
}

static void open_inline(Build *b, Flow *f, Chain *c, WebNode *n, Style *s) {
    c->up = f->chain;
    c->cur = c->latest = NULL;
    c->style = s;
    c->node = n;
    f->chain = c;
    if (has_edges(s)) {
        chain_box(b, f, c);
        f->line->has_content = 1;
    }
}

static void close_inline(Build *b, Flow *f, Chain *c) {
    if (!c->latest) chain_box(b, f, c); /* empty, but it may be the target of a link */
    f->chain = c->up;
}

static void pseudo(Build *b, Flow *f, WebNode *n, int which) {
    Style *s = n->pseudo ? n->pseudo->v[which] : NULL;
    if (!s) return;
    run_counters(b, n, s);
    if (s->display == DISP_INLINE) {
        Chain c;
        open_inline(b, f, &c, n, s);
        generated(b, f, n, s);
        close_inline(b, f, &c);
        return;
    }
    Flow in = {0};
    Box *x = new_box(b, BOX_BLOCK, s, n);
    x->anon = 1; /* not the element itself, as far as anchors go */
    Saved old = enter(b, x);
    in.block = x;
    generated(b, &in, n, s);
    finish_flow(&in);
    leave(b, old);
    place(b, f, x);
}

static void inline_element(Build *b, Flow *f, WebNode *n, Style *s) {
    Box *x = replaced_element(b, n, s), *cb = b->cb;
    const char *alt = n->tag == TAG_img ? web_attr(n, "alt") : NULL;
    if (x) {
        leave(b, enter(b, x));
        place(b, f, x);
        return;
    }
    if (s->orient != b->orient || (b->orient && b->orient != OR_CCW && s->combine_upright && n->first)) {
        int turn = s->orient != b->orient;
        Style *own = k_arena_alloc(&b->d->arena, sizeof(*own));
        *own = *s;
        if (turn) own->display = DISP_INLINE_BLOCK;
        else own->text_orientation = TO_SIDEWAYS; /* the whole box is turned back */
        x = make(b, n, own);
        if (turn) {
            place(b, f, x);
            return;
        }
        x->tcy = 1;
        place(b, f, x);
        return;
    }
    Chain c;
    open_inline(b, f, &c, n, s);
    if (s->position == POS_RELATIVE) {
        b->cb = chain_box(b, f, &c);
        b->cb->positioned = 1;
    }
    pseudo(b, f, n, PSEUDO_BEFORE);
    if (alt) add_text(b, f, alt, (u32)strlen(alt), s, n);
    if (s->display == DISP_RUBY) ruby(b, f, n);
    else children(b, f, n);
    pseudo(b, f, n, PSEUDO_AFTER);
    b->cb = cb;
    close_inline(b, f, &c);
}

static void element(Build *b, Flow *f, WebNode *n) {
    Style *s = n->style;
    if (!s || s->display == DISP_NONE) return;
    const WebNode *link = b->link;
    if (n->tag == TAG_a && web_attr(n, "href")) b->link = n;
    run_counters(b, n, s);
    /* no inline box around it: its font is made for very tall lines */
    if (n->tag == TAG_math && s->display == DISP_INLINE && s->position == POS_STATIC && !s->flt && s->orient == b->orient) {
        equation(b, f, n);
        goto done;
    }
    switch (s->display) {
    case DISP_CONTENTS:
        pseudo(b, f, n, PSEUDO_BEFORE);
        children(b, f, n);
        pseudo(b, f, n, PSEUDO_AFTER);
        break;
    case DISP_TAB:
        add_inline(b, f, new_box(b, BOX_TAB, s, n));
        f->line->has_content = 1;
        break;
    case DISP_ROW_GROUP: case DISP_HEADER_GROUP: case DISP_FOOTER_GROUP: case DISP_ROW: case DISP_CELL: case DISP_CAPTION:
        stray_table_part(b, f, n);
        break;
    case DISP_COLUMN: case DISP_COLUMN_GROUP: break;
    case DISP_INLINE: case DISP_RUBY: case DISP_RUBY_BASE: case DISP_RUBY_TEXT: case DISP_RUBY_TEXT_CONTAINER:
        if (n->tag == TAG_br && !n->ns) {
            add_inline(b, f, new_box(b, BOX_BR, s, n));
            f->line->has_content = 1;
        } else if (n->tag == TAG_wbr && !n->ns) {
            add_inline(b, f, new_box(b, BOX_WBR, s, n));
        } else {
            inline_element(b, f, n, s);
        }
        break;
    default: place(b, f, make(b, n, s));
    }
    done:
    end_scope(b, n);
    b->link = link;
}

static void children(Build *b, Flow *f, WebNode *n) {
    if (n->tag == TAG_math) {
        equation(b, f, n);
        return;
    }
    for (WebNode *c = n->first; c; c = c->next) {
        if (c->name) element(b, f, c);
        else add_text(b, f, c->text, c->text_len, flow_style(f), n);
    }
}

/* Each <foreignObject> is a small page of its own. */
static void foreign(Build *b) {
    WebDoc *d = b->d;
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        if (!n->name || n->ns != WEB_NS_SVG || strcmp(n->name, "foreignobject") || !n->style || n->style->display == DISP_NONE) continue;
        Style *s = k_arena_alloc(&d->arena, sizeof(*s));
        *s = *n->style;
        s->display = DISP_FLOW_ROOT;
        s->position = POS_RELATIVE;
        s->flt = FLOAT_NONE;
        s->opacity = 1;
        s->transform.n = s->filter.n = s->mask_image.n = 0; /* the drawing sees to these */
        s->clip_path = NULL;
        b->orient = OR_NONE;
        Box *x = new_box(b, BOX_BLOCK, s, n);
        x->bfc = x->positioned = x->stacking = 1;
        n->box = x;
        b->cb = b->sc = x;
        Flow f = {0};
        Saved outside;
        int turn = web_orient(s->writing_mode);
        f.block = turn ? turned_contents(b, x, web_oriented(&d->arena, s, turn), &outside) : x;
        children(b, &f, n);
        finish_flow(&f);
        if (turn) end_turn(b, outside, OR_NONE);
        K_PUSH(d->foreign, d->nforeign, d->cforeign, x);
    }
}

void web_build_foreign(WebDoc *d) {
    Build *b = k_alloc(sizeof(*b));
    b->d = d;
    foreign(b);
    k_free(b->counters);
    k_free(b);
}

void web_build_boxes(WebDoc *d) {
    Build *b = k_alloc(sizeof(*b)); /* the anonymous style cache is too big for the stack */
    b->d = d;
    Style *s = d->root->style;
    b->orient = d->vertical;
    s->display = DISP_BLOCK;
    s->flt = FLOAT_NONE;
    s->position = POS_RELATIVE;
    Box *root = new_box(b, BOX_BLOCK, s, d->root);
    root->bfc = root->positioned = root->stacking = 1;
    d->root_box = b->cb = b->sc = root;
    Flow f = {0};
    f.block = root;
    run_counters(b, d->root, s);
    children(b, &f, d->root);
    finish_flow(&f);
    d->pictures = b->images;
    foreign(b);
    k_free(b->counters);
    k_free(b);
}
