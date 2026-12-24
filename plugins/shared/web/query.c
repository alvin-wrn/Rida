/* Text, links and anchors of a laid out document. */
#include "web/paint/paint.h"
#include "web/text/unicode.h"

/* Where coordinates of a subtree end up: columns move parts of a strip. */
typedef struct Frame {
    const struct Frame *up;
    const Slices *s;
    float x, y; /* of the columns' border box, in the outer frame */
    const Box *turn; /* or of a box whose contents are turned */
} Frame;

static void turned(KMat m, float *x, float *y, float *w, float *h) {
    KPt a = k_mat_apply(m, *x, *y), b = k_mat_apply(m, *x + *w, *y + *h);
    *x = K_MIN(a.x, b.x);
    *y = K_MIN(a.y, b.y);
    *w = K_MAX(a.x, b.x) - *x;
    *h = K_MAX(a.y, b.y) - *y;
}

static void to_page(const WebDoc *d, const Frame *f, float *x, float *y, float *w, float *h) {
    for (; f; f = f->up) {
        if (f->turn) {
            turned(web_turn_mat(f->turn), x, y, w, h);
            *x += f->x;
            *y += f->y;
            continue;
        }
        Slice s = web_slice(f->s, web_slice_at(f->s, *y));
        *x += f->x + s.x;
        *y += f->y + s.y - s.from;
    }
    if (d->vertical) {
        float from;
        turned(web_strip_mat(d, web_strip_at(d, *y, *h), &from), x, y, w, h);
    }
}

typedef struct Walk {
    const WebDoc *d;
    WebTextFn text;
    WebLinkFn link;
    void *user;
    KBuf buf;
    int stop, depth, joined; /* joined: more of the line follows after the equation we are in */
    float y0, y1;
    const WebNode *math; /* the last equation given as LaTeX; it may be in several pieces */
    /* a link being gathered along a line */
    const WebNode *open;
    float r[4];
} Walk;

static void flush_link(Walk *w, const Frame *f) {
    if (!w->open) return;
    const char *href = web_attr(w->open, "href");
    float x = w->r[0], y = w->r[1], rw = w->r[2] - x, rh = w->r[3] - y;
    w->open = NULL;
    if (!href || rw <= 0 || rh <= 0) return;
    to_page(w->d, f, &x, &y, &rw, &rh);
    char *u = web_url_resolve(w->d->url, href);
    if (!w->link(w->user, u, x, y, rw, rh)) w->stop = 1;
    k_free(u);
}

static void add_link(Walk *w, const Frame *f, const WebNode *n, float x, float y, float rw, float rh) {
    if (w->open != n) flush_link(w, f);
    if (!n) return;
    if (!w->open) {
        w->open = n;
        w->r[0] = x;
        w->r[1] = y;
        w->r[2] = x + rw;
        w->r[3] = y + rh;
        return;
    }
    w->r[0] = K_MIN(w->r[0], x);
    w->r[1] = K_MIN(w->r[1], y);
    w->r[2] = K_MAX(w->r[2], x + rw);
    w->r[3] = K_MAX(w->r[3], y + rh);
}

static void emit(Walk *w, const Frame *f, const char *s, size_t n, float x, float y, float rw, float rh, int end) {
    if (!n || w->stop) return;
    w->buf.len = 0;
    k_buf_append(&w->buf, s, n);
    to_page(w->d, f, &x, &y, &rw, &rh);
    if (!w->text(w->user, k_buf_cstr(&w->buf), x, y, rw, rh, end)) w->stop = 1;
}

static u32 text_after(const Inline *in, const Atom *v, int n, int i) { return i + 1 < n ? v[i + 1].text : in->len; }

/* A text fragment, a word at a time. */
static void words(Walk *w, const Frame *fr, const Inline *in, const Frag *f, float bx, float by, float top, float h, int end) {
    const Atom *v = f->alt ? in->first_atoms : in->atoms;
    int n = f->alt ? in->nfirst : in->natoms;
    float x = f->rtl ? f->x + f->w : f->x;
    for (int i = f->a0; i < f->a1 && !w->stop;) {
        float start = x, adv = 0;
        int e = i;
        u32 from = v[i].text;
        while (e < f->a1) {
            const Atom *a = &v[e];
            adv += a->adv + (a->flags & AF_SPACE ? f->space_add : a->flags & AF_CJK ? f->cjk_add : 0);
            e++;
            if (a->flags & AF_SPACE || a->type == ATOM_TAB || (a->flags & AF_CJK && e - i >= 8)) break;
        }
        x += f->rtl ? -adv : adv;
        u32 to = text_after(in, v, n, e - 1);
        /* the space that hangs at the end of a line is still part of the text */
        emit(w, fr, in->text + from, to > from ? to - from : 0, bx + (f->rtl ? x : start), by + top, adv, h, end && e == f->a1);
        i = e;
    }
}

static void walk(Walk *w, const Frame *f, const Box *b, float x, float y);

static void out_of_line(Walk *w, const Frame *f, const Box *b, float x, float y, int abs) {
    for (const Box *c = b->first; c; c = c->next) {
        if ((abs ? c->abs || c->note : c->flt) != 0) walk(w, f, c, x + c->x, y + c->y);
        else if (c->type == BOX_INLINE) out_of_line(w, f, c, x, y, abs);
    }
}

/* An equation as its LaTeX, over all that it takes of this line. 0 if it has none. */
static int equation(Walk *w, const Frame *f, const Inline *in, const Line *ln, int i, int last, float x, float y) {
    const WebNode *n = in->frags[i].box->node;
    const char *src = w->math == n ? "" : web_math_source(n), *display;
    if (!src) return 0;
    if (w->math == n) return 1;
    w->math = n;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int k = i; k < ln->f1; k++) {
        const Frag *g = &in->frags[k];
        if (g->type != FRAG_OBJECT || g->box->type != BOX_MATH || g->box->node != n) continue;
        x0 = K_MIN(x0, g->x), y0 = K_MIN(y0, g->y), x1 = K_MAX(x1, g->x + g->w), y1 = K_MAX(y1, g->y + g->h);
        i = k;
    }
    KBuf b = {0};
    const char *mark = (display = web_attr(n, "display")) && !strcmp(display, "block") ? "$$" : "$";
    k_buf_fmt(&b, "%s%s%s", mark, src, mark);
    emit(w, f, (char *)b.data, b.len, x + x0, y + y0, x1 - x0, y1 - y0, i == last && !w->joined);
    k_buf_free(&b);
    return 1;
}

static void lines(Walk *w, const Frame *f, const Box *b, float x, float y) {
    const Inline *in = b->inl;
    out_of_line(w, f, b, x, y, 0);
    for (int l = 0; in && l < in->nlines && !w->stop; l++) {
        const Line *ln = &in->lines[l];
        int last = -1;
        for (int i = ln->f0; i < ln->f1; i++)
            if (in->frags[i].type != FRAG_BOX) last = i;
        for (int i = ln->f0; i < ln->f1 && !w->stop; i++) {
            const Frag *g = &in->frags[i];
            const Style *s = g->box->style;
            if (g->type == FRAG_BOX || s->visibility != VIS_VISIBLE) continue;
            if (g->type == FRAG_OBJECT) {
                if (w->link && g->box->type == BOX_REPLACED) add_link(w, f, g->box->link, x + g->x, y + g->y, g->w, g->h);
                else if (!w->text || g->box->type != BOX_MATH || !equation(w, f, in, ln, i, last, x, y)) {
                    int more = g->box->type == BOX_MATH && i != last;
                    w->joined += more;
                    walk(w, f, g->box, x + g->box->x, y + g->box->y);
                    w->joined -= more;
                }
                continue;
            }
            /* a height that suits selection: the font's, whatever the line height */
            float h = g->h, top = g->y - h * 0.8f;
            if (w->link) add_link(w, f, g->box->link, x + g->x, y + top, g->w, h);
            else words(w, f, in, g, x, y, top, h, i == last && !w->joined);
        }
        if (w->link) flush_link(w, f);
    }
    out_of_line(w, f, b, x, y, 1);
}

static void walk(Walk *w, const Frame *f, const Box *b, float x, float y) {
    if (w->stop || w->depth > WEB_MAX_NESTING || (b->style->visibility != VIS_VISIBLE && !b->first)) return;
    if (!f && !w->d->vertical && (y + b->ink[3] < w->y0 || y + b->ink[1] > w->y1)) return;
    w->depth++;
    Frame in = {f, b->slices, x, y, b->type == BOX_TURN ? b : NULL};
    if (b->slices || in.turn) {
        f = &in;
        x = y = 0;
    }
    if (b->type == BOX_REPLACED && w->link) {
        add_link(w, f, b->link, x, y, b->w, b->h);
        flush_link(w, f);
    }
    if (b->marker_box && w->text) walk(w, f, b->marker_box, x + b->marker_box->x, y + b->marker_box->y);
    if (b->table)
        for (const Box *c = b->table->captions; c; c = c->next) walk(w, f, c, x + c->x, y + c->y);
    if (b->lines) lines(w, f, b, x, y);
    else
        for (const Box *c = b->first; c && !w->stop; c = c->next) {
            int more = b->type == BOX_MATH && c->next;
            w->joined += more;
            walk(w, f, c, x + c->x, y + c->y);
            w->joined -= more;
        }
    w->depth--;
}

static int run(const WebDoc *d, float y0, float y1, WebTextFn text, WebLinkFn link, void *user) {
    Walk w;
    memset(&w, 0, sizeof(w));
    w.d = d;
    w.text = text;
    w.link = link;
    w.user = user;
    w.y0 = y0;
    w.y1 = y1;
    if (d->root_box) walk(&w, NULL, d->root_box, 0, 0);
    k_buf_free(&w.buf);
    return !w.stop;
}

int web_doc_text(const WebDoc *d, WebTextFn fn, void *user) { return run(d, -1e30f, 1e30f, fn, NULL, user); }
int web_doc_links(const WebDoc *d, WebLinkFn fn, void *user) { return run(d, -1e30f, 1e30f, NULL, fn, user); }
int web_doc_text_in(const WebDoc *d, float y0, float y1, WebTextFn fn, void *user) { return run(d, y0, y1, fn, NULL, user); }
int web_doc_links_in(const WebDoc *d, float y0, float y1, WebLinkFn fn, void *user) { return run(d, y0, y1, NULL, fn, user); }

/* ---- anchors ----------------------------------------------------------------------- */

/* Top of a box on the page. */
static float page_y(const WebDoc *d, const Box *b) {
    float x = 0, y = 0, w = 0, h = 0;
    const Box *q = b;
    if (b->type == BOX_INLINE) { /* where its first fragment is */
        while (q && q->type == BOX_INLINE) q = q->parent;
        const Inline *in = q ? q->inl : NULL;
        for (int l = 0; in && l < in->nlines; l++)
            for (int i = in->lines[l].f0; i < in->lines[l].f1; i++)
                if (in->frags[i].box == b) {
                    x = in->frags[i].x;
                    y = K_MIN(in->lines[l].y, in->frags[i].y);
                    l = in->nlines;
                    break;
                }
    }
    /* columns are resolved from the inside out */
    for (; q; q = q->parent) {
        if (q->slices) {
            Slice s = web_slice(q->slices, web_slice_at(q->slices, y));
            if (q != b) y += s.y - s.from, x += s.x;
        }
        x += q->x;
        y += q->y;
        if (q->parent && q->parent->type == BOX_TURN) turned(web_turn_mat(q->parent), &x, &y, &w, &h);
    }
    to_page(d, NULL, &x, &y, &w, &h);
    return K_CLAMP(y, 0, d->height);
}

void web_find_anchors(WebDoc *d) {
    float last = 0;
    for (const WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        if (!n->name) continue;
        const char *id = n->id;
        if (!id && n->tag == TAG_a) id = web_attr(n, "name");
        if (!id || !*id) continue;
        if (n->box) last = page_y(d, n->box);
        Anchor a = {id, last};
        K_PUSH(d->anchors, d->nanchors, d->canchors, a);
    }
}

int web_doc_anchor(const WebDoc *d, const char *id, float *y) {
    for (int i = 0; i < d->nanchors; i++) {
        if (strcmp(d->anchors[i].id, id)) continue;
        *y = d->anchors[i].y;
        return 1;
    }
    return 0;
}

void web_doc_anchors(const WebDoc *d, WebAnchorFn fn, void *user) {
    for (int i = 0; i < d->nanchors; i++) fn(user, d->anchors[i].id, d->anchors[i].y);
}
