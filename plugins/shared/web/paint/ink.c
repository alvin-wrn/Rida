/* How far each box paints, so that a tile only visits what touches it. */
#include "web/layout/math.h"
#include "web/paint/paint.h"

static void cover(float r[4], float x0, float y0, float x1, float y1) {
    r[0] = K_MIN(r[0], x0);
    r[1] = K_MIN(r[1], y0);
    r[2] = K_MAX(r[2], x1);
    r[3] = K_MAX(r[3], y1);
}

static float shadow_reach(const CssList *l) {
    float m = 0;
    const CssShadow *v = l->v;
    for (int i = 0; i < l->n; i++) {
        float x = v[i].x < 0 ? -v[i].x : v[i].x, y = v[i].y < 0 ? -v[i].y : v[i].y;
        m = K_MAX(m, K_MAX(x, y) + v[i].blur * 1.5f + K_MAX(v[i].spread, 0));
    }
    return m;
}

static void apply(KMat m, float r[4]) {
    float o[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < 4; i++) {
        KPt q = k_mat_apply(m, r[i & 1 ? 2 : 0], r[i & 2 ? 3 : 1]);
        cover(o, q.x, q.y, q.x, q.y);
    }
    memcpy(r, o, sizeof(o));
}

static void ink(Box *b, int depth);

static void add_child(float r[4], Box *c, int depth) {
    ink(c, depth + 1);
    cover(r, c->x + c->ink[0], c->y + c->ink[1], c->x + c->ink[2], c->y + c->ink[3]);
}

static void ink(Box *b, int depth) {
    const Style *s = b->style;
    float r[4] = {0, 0, b->w, b->h};
    if (depth > WEB_MAX_NESTING * 2) return;
    if (b->type == BOX_INLINE || b->type == BOX_TEXT) memset(r, 0, sizeof(r));
    if (b->type == BOX_TURN) {
        ink(b->first, depth + 1);
        memcpy(r, b->first->ink, sizeof(r));
        apply(web_turn_mat(b), r);
        memcpy(b->ink, r, sizeof(r));
        return;
    }
    for (Box *c = b->first; c; c = c->next) add_child(r, c, depth);
    if (b->type == BOX_MATH && b->math->n) cover(r, -s->font_size * 0.4f, -s->font_size * 0.4f, b->w + s->font_size * 0.4f, b->h + s->font_size * 0.4f);
    if (b->marker_box) add_child(r, b->marker_box, depth);
    if (b->table) {
        for (Box *c = b->table->captions; c; c = c->next) add_child(r, c, depth);
        for (int i = 0; i < b->table->nheads; i++) cover(r, 0, b->table->heads[i], b->w, b->table->heads[i] + b->table->header_h);
        for (int i = 0; i < 4; i++) r[i] += i < 2 ? -b->table->edge[0] : b->table->edge[2];
    }
    if (b->lines && b->inl) {
        const Inline *in = b->inl;
        for (int i = 0; i < in->nfrags; i++) {
            const Frag *f = &in->frags[i];
            const Style *t = f->box->style;
            if (f->type == FRAG_OBJECT) continue; /* a child: already counted */
            /* letters may leave their box: italics, tall accents, swashes */
            float m = t->font_size * 0.6f + shadow_reach(&t->text_shadow) + shadow_reach(&t->box_shadow) + (t->filter.n ? web_filter_reach(t) : 0);
            if (f->type == FRAG_BOX) cover(r, f->x - m, f->y - m, f->x + f->w + m, f->y + f->h + m);
            else cover(r, f->x - m, f->y - f->h - m, f->x + f->w + m, f->y + f->h * 0.5f + m);
        }
    }
    if (b->slices && b->slices->n > 1) {
        const Slices *c = b->slices;
        float w = (float)K_MIN(c->n, c->rows.per) * (c->w + c->gap), first = r[0], lastx = r[2];
        Slice end = web_slice(c, c->n - 1);
        r[0] = K_MIN(0, first) - (c->rtl ? w : 0);
        r[1] = K_MIN(0, end.y);
        r[2] = K_MAX(b->w, lastx) + w;
        r[3] = K_MAX(b->h, end.y + end.h);
    }
    if (s->overflow_x != OVER_VISIBLE && b->type != BOX_INLINE) {
        r[0] = r[1] = 0;
        r[2] = b->w;
        r[3] = b->h;
    }
    float out = shadow_reach(&s->box_shadow) + (s->outline_width.v > 0 ? s->outline_width.v + K_MAX(s->outline_offset.v, 0) : 0);
    if (s->border_image.n)
        for (int i = 0; i < 4; i++) out = K_MAX(out, web_image_outset(s, b->border, i));
    if (b->type != BOX_INLINE && b->type != BOX_TEXT) cover(r, -out, -out, b->w + out, b->h + out);
    if (s->filter.n) {
        float m = web_filter_reach(s);
        cover(r, r[0] - m, r[1] - m, r[2] + m, r[3] + m);
    }
    if (s->transform.n && b->type != BOX_INLINE && b->type != BOX_TEXT) apply(web_box_transform(b), r);
    memcpy(b->ink, r, sizeof(r));
}

void web_compute_ink(WebDoc *d) {
    if (d->root_box) ink(d->root_box, 0);
    for (int i = 0; i < d->nforeign; i++) ink(d->foreign[i], 0);
}
