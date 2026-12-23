/* Opening a document: text, tree, style sheets, boxes, layout. */
#include "web/css/hints.h"
#include "web/paint/paint.h"
#include "web/svg/svg.h"

#include <math.h>

#define MAX_IMPORT_DEPTH 8
#define MAX_SHEETS 256

typedef struct Loader {
    WebDoc *d;
    CssCascade *c;
    int sheets;
} Loader;

static void use_sheet(Loader *l, const CssSheet *s, int origin, const CssMedia *media, int layer, int depth) {
    WebDoc *d = l->d;
    if (!s || depth > MAX_IMPORT_DEPTH || ++l->sheets > MAX_SHEETS || !css_media_match(media, &d->view)) return;
    for (int i = 0; i < s->nimports; i++) {
        const CssImport *im = &s->imports[i];
        if (css_media_match(im->media, &d->view))
            use_sheet(l, web_env_sheet(d->env, im->url), origin, NULL, css_cascade_layers(l->c, s, im->nlayers, layer, im->layer), depth + 1);
    }
    for (int i = 0; i < s->nfaces; i++) K_PUSH(d->font_rules, d->nfont_rules, d->cfont_rules, &s->faces[i]);
    for (int i = 0; i < s->ncounters; i++) K_PUSH(d->counter_styles.v, d->counter_styles.n, d->counter_styles.cap, &s->counters[i]);
    css_cascade_add(l->c, s, origin, layer);
}

static const CssMedia *media_attr(WebDoc *d, const WebNode *n) {
    const char *v = web_attr(n, "media");
    if (!v || !*v) return NULL;
    CssMedia *m = k_arena_alloc(&d->arena, sizeof(*m));
    m->t = css_tokenize(&d->arena, v, strlen(v), "", &m->n);
    return m;
}

static int is_style_link(const WebNode *n) {
    const char *rel = web_attr(n, "rel");
    int sheet = 0;
    for (const char *s = rel; s && *s;) {
        size_t k = strcspn(s, " \t\n");
        if (k == 10 && !k_strnicmp(s, "stylesheet", 10)) sheet = 1;
        if (k == 9 && !k_strnicmp(s, "alternate", 9)) return 0;
        s += k;
        s += strspn(s, " \t\n");
    }
    return sheet;
}

static void author_sheets(Loader *l) {
    WebDoc *d = l->d;
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        if (!n->name) continue;
        if (n->tag == TAG_link && is_style_link(n) && web_attr(n, "href")) {
            char *u = web_url_resolve(d->url, web_attr(n, "href"));
            use_sheet(l, web_env_sheet(d->env, u), 1, media_attr(d, n), 0, 0);
            k_free(u);
        } else if (n->tag == TAG_style) {
            KBuf t = {0};
            for (const WebNode *c = n->first; c; c = c->next)
                if (!c->name) k_buf_append(&t, c->text, c->text_len);
            if (t.len) {
                CssSheet *s = css_sheet_parse(k_buf_cstr(&t), t.len, d->url);
                K_PUSH(d->own_sheets, d->nown_sheets, d->cown_sheets, s);
                use_sheet(l, s, 1, media_attr(d, n), 0, 0);
            }
            k_buf_free(&t);
        }
    }
}

static int has_background(const Style *s) {
    return s->background.v >> 24 || s->background.current ||
           (s->bg_image.n && ((const CssImage *)s->bg_image.v)[0].kind != IMG_NONE);
}

/* The page takes the background of <html>, or of <body> when that has none. */
static void choose_canvas(WebDoc *d) {
    d->canvas_box = d->root_box;
    if (has_background(d->root->style)) {
        d->canvas_style = d->root->style;
        return;
    }
    const WebNode *body = web_find_tag(d->root, TAG_body);
    if (body && body->style && has_background(body->style)) d->canvas_style = body->style;
}

/* ---- vertical writing ------------------------------------------------------------ */

/* Layout always works with horizontal lines. For vertical text the sides of
 * every style are renamed: the right of the page is the top of the layout. */
static void turn_style(Style *s) {
    static const int from[4] = {1, 2, 3, 0}; /* logical top, right, bottom, left */
    if (s->turned) return;
    Style o = *s;
    s->turned = 1;
    for (int i = 0; i < 4; i++) {
        s->margin[i] = o.margin[from[i]];
        s->padding[i] = o.padding[from[i]];
        s->border_width[i] = o.border_width[from[i]];
        s->border_style[i] = o.border_style[from[i]];
        s->border_color[i] = o.border_color[from[i]];
        s->inset[i] = o.inset[from[i]];
    }
    s->width = o.height;
    s->height = o.width;
    s->min_width = o.min_height;
    s->min_height = o.min_width;
    s->max_width = o.max_height;
    s->max_height = o.max_width;
    if (o.aspect > 0) s->aspect = 1 / o.aspect;
}

static void turn_tree(WebDoc *d) {
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        if (!n->name || !n->style || n->ns) continue;
        turn_style(n->style);
        for (int p = 0; n->pseudo && p < PSEUDO_COUNT; p++)
            if (n->pseudo->v[p]) turn_style(n->pseudo->v[p]);
    }
}

/* ---- opening ------------------------------------------------------------------------ */

static void free_box(Box *b) {
    for (Box *c = b->first; c; c = c->next) free_box(c);
    if (b->marker_box) free_box(b->marker_box);
    k_free(b->layers);
    if (!b->table) return;
    for (Box *c = b->table->captions; c; c = c->next) free_box(c);
    k_free(b->table->cells);
    k_free(b->table->heads);
}

static void drop_layout(WebDoc *d) {
    if (d->root_box) free_box(d->root_box);
    d->root_box = NULL;
    for (int i = 0; i < d->nforeign; i++) free_box(d->foreign[i]);
    d->nforeign = 0;
    for (Inline *i = d->inlines, *next; i; i = next) {
        next = i->next;
        k_free(i->text);
        k_free(i->atoms);
        k_free(i->first_atoms);
        k_free(i->lines);
        k_free(i->frags);
        k_free(i->levels);
        k_free(i->moves);
        k_free(i->first_moves);
        k_free(i);
    }
    d->inlines = NULL;
    d->ninline_abs = d->nnotes = d->nreserve = d->text_size = 0;
}

/* Notes the sizes of the containers; 1 if any is not what the styles assumed. */
static int measure_containers(WebDoc *d) {
    int changed = 0;
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        const Box *b = n->box;
        if (!n->name || !n->style || !n->style->container_type || !b) continue;
        float w = b->w - web_edges(b, 0), h = b->h - web_edges(b, 1), *v = (float *)n->container;
        if (d->vertical) {
            float t = w;
            w = h, h = t;
        }
        if (n->style->container_type == CT_INLINE) *(d->vertical ? &w : &h) = d->vertical ? d->view.width : d->view.height;
        if (v && fabsf(v[0] - w) < 0.5f && fabsf(v[1] - h) < 0.5f) continue;
        n->container = v = k_arena_alloc(&d->arena, 2 * sizeof(*v));
        v[0] = w;
        v[1] = h;
        changed = 1;
    }
    return changed;
}

static void style_and_layout(WebDoc *d, CssCascade *c) {
    /* sizes of containers reach the styles one level of nesting per turn */
    for (int turn = 0; turn < 4; turn++) {
        int again = css_cascade_run(c, d->root, d->url);
        const WebNode *body = web_find_tag(d->root, TAG_body);
        web_svg_fonts(d);
        if (d->is_image) {
            web_build_foreign(d);
            web_layout_foreign(d);
            return;
        }
        if (!d->view.fixed && d->view.page_height <= 0)
            d->vertical = d->root->style->writing_mode != WM_HORIZONTAL || (body && body->style && body->style->writing_mode != WM_HORIZONTAL);
        choose_canvas(d);
        if (d->vertical) turn_tree(d);
        web_build_boxes(d);
        web_layout_doc(d);
        web_layout_foreign(d);
        if (!again || turn == 3 || !measure_containers(d)) return;
        drop_layout(d);
        for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) n->box = NULL;
    }
}

WebDoc *web_doc_open(WebEnv *env, const char *url, const u8 *data, size_t n, const WebView *view) {
    WebDoc *d = k_alloc(sizeof(*d));
    d->env = env;
    d->view = *view;
    d->url = k_strdup(url);
    if (view->font_family) d->view.font_family = k_arena_strdup(&d->arena, view->font_family);
    d->is_image = view->fixed == 2;
    size_t m = n;
    char *text = web_to_utf8(data, n, &m);
    d->root = web_parse_html(&d->arena, text ? text : (const char *)data, text ? m : n);
    if (d->is_image) {
        d->svg = web_find_tag(d->root, TAG_svg);
        float w = 0, h = 0, ratio = 0;
        if (d->svg) web_svg_size(d->svg, &w, &h, &ratio);
        if (w <= 0) w = 300;
        if (h <= 0) h = ratio > 0 ? w / ratio : 150;
        d->width = d->view.width = w;
        d->height = d->view.height = h;
    }
    Loader l = {d, css_cascade_new(&d->arena, &d->view), 0};
    use_sheet(&l, web_env_default_sheet(env, web_ua_css), 0, NULL, 0, 0);
    use_sheet(&l, web_env_default_sheet(env, web_ua_math_css), 0, NULL, 0, 0);
    if (view->user_css) use_sheet(&l, web_env_default_sheet(env, view->user_css), 0, NULL, 0, 0);
    author_sheets(&l);
    style_and_layout(d, l.c);
    css_cascade_free(l.c);
    k_free(text);
    d->view.user_css = NULL;
    web_compute_ink(d);
    if (d->is_image) {
        d->memory += d->arena.total;
        return d;
    }
    web_find_anchors(d);
    d->memory += d->arena.total + sizeof(*d);
    return d;
}

void web_doc_free(WebDoc *d) {
    if (!d) return;
    drop_layout(d);
    web_free_shapers(d);
    for (int i = 0; i < d->nown_sheets; i++) css_sheet_free(d->own_sheets[i]);
    k_free(d->own_sheets);
    k_free(d->faces);
    k_free(d->font_rules);
    k_free((void *)d->counter_styles.v);
    k_free(d->inline_abs);
    k_free(d->foreign);
    k_free(d->notes);
    k_free(d->reserve);
    k_free(d->anchors);
    k_free(d->url);
    k_arena_free(&d->arena);
    k_free(d);
}

void web_doc_size(const WebDoc *d, float *w, float *h) {
    *w = d->width;
    *h = d->height;
}

size_t web_doc_memory(const WebDoc *d) { return d->memory; }
int web_doc_page_count(const WebDoc *d) { return K_MAX(d->pages, 1); }
