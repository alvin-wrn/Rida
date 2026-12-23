/* Floats of a block formatting context. */
#include "web/layout/box.h"

#define FAR 1e9f

void web_float_edges(const Bfc *f, float y, float h, float *x0, float *x1) {
    for (int side = 0; side < 2; side++) {
        for (int i = 0; i < f->n[side]; i++) {
            const FloatRect *r = &f->v[side][i];
            if (r->y1 <= y || r->y0 >= y + K_MAX(h, 0.01f)) continue;
            if (side) *x1 = K_MIN(*x1, r->x0);
            else *x0 = K_MAX(*x0, r->x1);
        }
    }
}

float web_float_next(const Bfc *f, float y) {
    float best = FAR;
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < f->n[side]; i++)
            if (f->v[side][i].y1 > y) best = K_MIN(best, f->v[side][i].y1);
    return best < FAR ? best : y;
}

float web_float_clear(const Bfc *f, int clear) {
    float y = -FAR;
    for (int side = 0; side < 2; side++) {
        if (clear != CLEAR_BOTH && clear != (side ? CLEAR_RIGHT : CLEAR_LEFT)) continue;
        for (int i = 0; i < f->n[side]; i++) y = K_MAX(y, f->v[side][i].y1);
    }
    return y;
}

float web_float_bottom(const Bfc *f) { return web_float_clear(f, CLEAR_BOTH); }

void web_float_add(Bfc *f, int side, float x0, float y0, float x1, float y1) {
    FloatRect r = {x0, y0, x1, y1};
    /* rects that ended above everything still to come would only slow us down */
    if (f->n[side] > 64) {
        int k = 0;
        for (int i = 0; i < f->n[side]; i++)
            if (f->v[side][i].y1 > y0 || i == f->n[side] - 1) f->v[side][k++] = f->v[side][i];
        f->n[side] = k;
    }
    K_PUSH(f->v[side], f->n[side], f->cap[side], r);
}

void web_bfc_free(Bfc *f) {
    k_free(f->v[0]);
    k_free(f->v[1]);
}

/* Leaves the position of the border box in c->x, c->y, in the context's space. */
void web_place_float(Layout *L, Box *c, float cb_w, Bfc *bfc, float left, float y) {
    Place p = web_place();
    int side = c->flt == FLOAT_RIGHT;
    p.shrink = 1;
    if (bfc->fy >= 0) p.fy = bfc->fy + y;
    web_layout_box(L, c, cb_w, &p);
    float w = c->w + c->margin[1] + c->margin[3], h = c->h + c->margin[0] + c->margin[2];
    if (c->style->clear) y = K_MAX(y, web_float_clear(bfc, c->style->clear));
    for (int s = 0; s < 2; s++) /* never above an earlier float */
        if (bfc->n[s]) y = K_MAX(y, bfc->v[s][bfc->n[s] - 1].y0);
    float x0, x1;
    for (int guard = 0;; guard++) {
        x0 = left;
        x1 = left + cb_w;
        web_float_edges(bfc, y, h, &x0, &x1);
        float next = web_float_next(bfc, y);
        if (w <= x1 - x0 + 0.01f || next <= y || guard > 1000) break;
        y = next;
    }
    if (bfc->fy >= 0) y += web_avoid_break(L, bfc->fy + y, h);
    float x = side ? x1 - w : x0;
    if (h > 0 && w > 0) web_float_add(bfc, side, x, y, x + w, y + h);
    c->x = x + c->margin[3];
    c->y = y + c->margin[0];
}
