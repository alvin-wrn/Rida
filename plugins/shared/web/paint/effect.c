/* Opacity, blending, filters, clip-path and masks: a box painted apart, changed
 * and put in its place. */
#include "web/paint/paint.h"
#include "web/svg/svg.h"

int web_has_effect(const Style *s) {
    if (s->opacity < 1 || s->blend || s->filter.n || s->clip_path) return 1;
    for (int i = 0; i < s->mask_image.n; i++)
        if (((const CssImage *)s->mask_image.v)[i].kind != IMG_NONE) return 1;
    return 0;
}

float web_filter_reach(const Style *s) {
    const CssFilter *f = s->filter.v;
    float r = 0;
    for (int i = 0; i < s->filter.n; i++) {
        float x = f[i].x < 0 ? -f[i].x : f[i].x, y = f[i].y < 0 ? -f[i].y : f[i].y;
        if (f[i].op == FILTER_BLUR) r += 3 * f[i].v;
        else if (f[i].op == FILTER_SHADOW) r += 3 * f[i].v + K_MAX(x, y);
        else if (f[i].op == FILTER_URL) r += 60; /* not known without reading it: what drawings usually need */
    }
    return r;
}

/* The space of effects written in SVG: for a box it starts at its corner. */
void web_space(const Painter *p, KMat *m, RectF *box) {
    *m = p->m;
    if (p->vw > 0) return;
    *m = k_mat_mul(k_mat(1, 0, 0, 1, box->x, box->y), p->m);
    box->x = box->y = 0;
}

static void clip_shape(Painter *p, const Style *s, RectF box, const Box *b, int orient) {
    const CssShape *c = s->clip_path;
    KMat m;
    if (c->kind == SHAPE_URL) {
        web_space(p, &m, &box);
        web_svg_clip(p, c->url, m, box);
        return;
    }
    KPath path = {0};
    float margin[4], border[4], pad[4];
    web_upright_sides(orient, b->margin, margin);
    web_upright_sides(orient, b->border, border);
    web_upright_sides(orient, b->pad, pad);
    web_shape_path(&path, c, s, box, margin, border, pad);
    if (path.nverbs) k_canvas_clip_path(p->c, &path, p->m, c->evenodd);
    else p->c->clip.x1 = p->c->clip.x0;
    k_path_free(&path);
}

int web_effect_begin(Painter *p, const Style *s, RectF box, const Box *b, KRect r, Effect *e) {
    Upright u;
    int orient = s->orient;
    web_stand_up(p, s, box, b->border, b->pad, &u);
    s = e->s = u.s;
    box = e->box = u.r;
    e->m = p->m;
    e->old = p->c;
    e->on = 1;
    e->layered = 0;
    e->save = k_canvas_save(p->c);
    float reach = s->filter.n ? web_filter_reach(s) : 0;
    KRect wide;
    r.x0--, r.y0--, r.x1++, r.y1++;
    k_canvas_clip_rect(p->c, r);
    if (s->clip_path) clip_shape(p, s, box, b, orient);
    if (s->mask_image.n && p->c->clip.x0 < p->c->clip.x1) web_paint_mask(p, s, box, u.border, u.pad);
    web_lay_down(p, &u);
    if (p->c->clip.x0 >= p->c->clip.x1 || p->c->clip.y0 >= p->c->clip.y1 || s->opacity <= 0) return 0;
    if (s->opacity < 1 || s->blend || s->filter.n) {
        if (reach > 0) { /* what is outside the clip leaks into it */
            int m = (int)K_MIN(reach * k_mat_scale(p->m) + 2, 2000);
            wide = p->c->clip;
            wide.x0 = K_MAX(wide.x0 - m, r.x0), wide.y0 = K_MAX(wide.y0 - m, r.y0);
            wide.x1 = K_MIN(wide.x1 + m, r.x1), wide.y1 = K_MIN(wide.y1 + m, r.y1);
            int w = K_MAX(wide.x1 - wide.x0, 0), h = K_MAX(wide.y1 - wide.y0, 0);
            k_canvas_init(&e->layer, k_alloc((size_t)w * (size_t)h * sizeof(u32) + 4), w, wide.x0, wide.y0, w, h);
        } else {
            e->layer = k_canvas_layer_begin(p->c);
        }
        p->c = &e->layer;
        e->layered = 1;
    }
    web_painter_update(p);
    return 1;
}

static void filters(Painter *p, const Style *s, KCanvas *l, RectF box) {
    const CssFilter *f = s->filter.v;
    int w = l->area.x1 - l->area.x0, h = l->area.y1 - l->area.y0;
    float k = k_mat_scale(p->m), m[20];
    for (int i = 0; i < s->filter.n && w > 0 && h > 0; i++) {
        if (f[i].op == FILTER_URL) {
            KMat to;
            RectF at = box;
            web_space(p, &to, &at);
            web_svg_filter(p, f[i].url, l, to, at);
        } else if (f[i].op == FILTER_BLUR) {
            web_fx_blur(l->px, w, h, f[i].v * k, f[i].v * k);
        } else if (f[i].op == FILTER_SHADOW) {
            KMat t = p->m;
            web_fx_shadow(l->px, w, h, t.a * f[i].x + t.c * f[i].y, t.b * f[i].x + t.d * f[i].y, f[i].v * k, web_color(f[i].color, s));
        } else {
            web_fx_color_matrix(f[i].op, f[i].v, m);
            web_fx_matrix(l->px, w * h, m, 0);
        }
    }
}

void web_effect_end(Painter *p, Effect *e) {
    if (e->layered) {
        if (e->s->filter.n) {
            KMat was = p->m;
            p->m = e->m;
            filters(p, e->s, &e->layer, e->box);
            p->m = was;
        }
        p->c = e->old;
        k_canvas_layer_end(p->c, &e->layer, e->s->opacity, (KBlend)e->s->blend);
    }
    k_canvas_restore(p->c, e->save);
    web_painter_update(p);
}
