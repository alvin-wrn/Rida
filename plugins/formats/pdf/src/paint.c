/* Putting paths and images on the canvas with the current graphics state. */
#include "image.h"
#include "interp.h"

#include <math.h>

void clip_release(KClipState s) {
    KCanvas c;
    memset(&c, 0, sizeof(c));
    c.mask = s.mask;
    k_canvas_done(&c);
}

static KClipState clip_copy(KClipState s) {
    KCanvas c;
    memset(&c, 0, sizeof(c));
    c.clip = s.clip;
    c.mask = s.mask;
    return k_canvas_save(&c);
}

static int same_clip(const KCanvas *c, const KClipState *s) {
    return c->mask == s->mask && !memcmp(&c->clip, &s->clip, sizeof(c->clip));
}

KClipState paint_begin(Interp *in) {
    KCanvas *c = in->canvas;
    KClipState was = k_canvas_save(c);
    SoftMask *m = in->gs.smask;
    if (!m) return was;
    /* Consecutive operations mostly share clip and mask: multiply them once.
     * Holding `base` keeps its address from being reused by another clip. */
    if (in->masked.mask != m || !same_clip(c, &in->masked.base)) {
        softmask_release(in->masked.mask);
        clip_release(in->masked.base);
        clip_release(in->masked.clip);
        m->refs++;
        in->masked.mask = m;
        in->masked.base = k_canvas_save(c);
        interp_spend(in, (double)(c->clip.x1 - c->clip.x0) * (c->clip.y1 - c->clip.y0));
        k_canvas_clip_layer(c, &m->layer, 0);
        in->masked.clip = k_canvas_save(c);
    } else {
        k_canvas_restore(c, clip_copy(in->masked.clip));
    }
    return was;
}

void paint_end(Interp *in, KClipState s) { k_canvas_restore(in->canvas, s); }

/* ---- geometry ------------------------------------------------------------ */

static void device_box(const float b[4], KMat m, float out[4]) {
    out[0] = out[1] = 1e30f;
    out[2] = out[3] = -1e30f;
    for (int i = 0; i < 4; i++) {
        KPt p = k_mat_apply(m, b[i & 1 ? 2 : 0], b[i & 2 ? 3 : 1]);
        out[0] = K_MIN(out[0], p.x);
        out[1] = K_MIN(out[1], p.y);
        out[2] = K_MAX(out[2], p.x);
        out[3] = K_MAX(out[3], p.y);
    }
}

int paint_touches(const Interp *in, const float box[4], KMat m, float margin) {
    float b[4];
    const KRect *c = &in->canvas->clip;
    device_box(box, m, b);
    return b[2] + margin >= (float)c->x0 && b[0] - margin <= (float)c->x1 && b[3] + margin >= (float)c->y0 &&
           b[1] - margin <= (float)c->y1;
}

/* Is the path an upright rectangle on the device? */
static int upright_rect(const KPath *p, KMat m, float r[4]) {
    if (p->npts < 4 || p->npts > 5) return 0;
    for (int i = 0; i < p->nverbs; i++)
        if (p->verbs[i] == K_CUBIC || (p->verbs[i] == K_MOVE && i)) return 0;
    KPt q[5];
    for (int i = 0; i < p->npts; i++) q[i] = k_mat_apply(m, p->pts[i].x, p->pts[i].y);
    const float eps = 0.01f;
    if (p->npts == 5 && (fabsf(q[4].x - q[0].x) > eps || fabsf(q[4].y - q[0].y) > eps)) return 0;
    int flat = fabsf(q[0].y - q[1].y) <= eps;
    for (int i = 0; i < 4; i++) {
        KPt a = q[i], b = q[(i + 1) & 3];
        if (fabsf((flat ^ (i & 1)) ? a.y - b.y : a.x - b.x) > eps) return 0;
    }
    r[0] = K_MIN(q[0].x, q[2].x);
    r[1] = K_MIN(q[0].y, q[2].y);
    r[2] = K_MAX(q[0].x, q[2].x);
    r[3] = K_MAX(q[0].y, q[2].y);
    return 1;
}

void paint_clip(Interp *in, const KPath *p, KMat m, int evenodd) {
    float r[4];
    if (!p->nverbs) return;
    if (upright_rect(p, m, r)) {
        /* Whatever a clip touches is inside it, and whole pixels need no mask. */
        KRect k;
        for (int i = 0; i < 4; i++) r[i] = K_CLAMP(r[i], -1e8f, 1e8f);
        k.x0 = (int)floorf(r[0] + 0.01f);
        k.y0 = (int)floorf(r[1] + 0.01f);
        k.x1 = (int)ceilf(r[2] - 0.01f);
        k.y1 = (int)ceilf(r[3] - 0.01f);
        k_canvas_clip_rect(in->canvas, k);
        return;
    }
    const KRect *c = &in->canvas->clip;
    interp_spend(in, (double)(c->x1 - c->x0) * (c->y1 - c->y0) / 8);
    k_canvas_clip_path(in->canvas, p, m, evenodd);
}

/* ---- paths --------------------------------------------------------------- */

static KPaint flat(const Interp *in, const Ink *ink, float alpha) {
    KPaint p = k_solid(ink->rgb);
    p.alpha = alpha;
    p.blend = in->gs.blend;
    return p;
}

void paint_ink(Interp *in, const Ink *ink, float alpha) {
    if (ink->pattern) {
        pattern_paint(in, ink, alpha);
    } else {
        KPaint p = flat(in, ink, alpha);
        k_canvas_fill_rect(in->canvas, in->canvas->clip, &p);
    }
}

static KStroke stroke_style(const GState *g) {
    KStroke s = {g->line_width, g->miter, g->cap, g->join, g->ndash ? g->dash : NULL, g->ndash, g->dash_phase};
    return s;
}

static void fill(Interp *in, const KPath *p, KMat m, int evenodd, const Ink *ink, float alpha) {
    if (ink->pattern) {
        KClipState s = k_canvas_save(in->canvas);
        paint_clip(in, p, m, evenodd);
        if (!interp_nothing_visible(in)) pattern_paint(in, ink, alpha);
        k_canvas_restore(in->canvas, s);
    } else {
        KPaint k = flat(in, ink, alpha);
        k_canvas_fill_path(in->canvas, p, m, evenodd, &k);
    }
}

void paint_fill(Interp *in, const KPath *p, KMat m, int evenodd) {
    float b[4], v[4];
    if (!k_path_bounds(p, b)) return;
    device_box(b, m, v);
    if (!paint_touches(in, b, m, 1)) return;
    KClipState s = paint_begin(in);
    float w = v[2] - v[0], h = v[3] - v[1];
    if ((w < 0.02f || h < 0.02f) && !in->gs.fill.pattern) {
        /* a line drawn as a shape without area still has to show */
        KStroke hair = {0, 0, K_CAP_BUTT, K_JOIN_MITER, NULL, 0, 0};
        KPaint k = flat(in, &in->gs.fill, in->gs.fill_alpha);
        if (w > 0.02f || h > 0.02f) k_canvas_stroke_path(in->canvas, p, m, &hair, &k);
    } else {
        interp_spend(in, (double)K_MIN(w, 20000.0f) * K_MIN(h, 20000.0f) / 16);
        fill(in, p, m, evenodd, &in->gs.fill, in->gs.fill_alpha);
    }
    paint_end(in, s);
}

void paint_stroke(Interp *in, const KPath *p, KMat m) {
    float b[4];
    const GState *g = &in->gs;
    if (!k_path_bounds(p, b)) return;
    float reach = g->line_width * K_MAX(hypotf(m.a, m.b), hypotf(m.c, m.d)) * (g->join == K_JOIN_MITER ? K_MAX(g->miter, 1.5f) : 1.5f);
    if (!paint_touches(in, b, m, reach / 2 + 2)) return;
    KStroke st = stroke_style(g);
    KPath cut = {0};
    KClipState s = paint_begin(in);
    interp_spend(in, p->npts * 200.0);
    if (g->stroke.pattern) {
        float scale = k_mat_scale(m);
        if (scale > 0) {
            if (st.width * scale < 1) st.width = 1 / scale;
            k_path_stroke(&cut, p, &st, scale);
            fill(in, &cut, m, 0, &g->stroke, g->stroke_alpha);
        }
    } else {
        /* The canvas never draws less than a pixel: finer lines are made fainter
         * instead, or drawings full of them would turn into black blots. */
        float wide = g->line_width * k_mat_scale(m);
        float fade = wide > 0 && wide < 1 ? K_MAX(wide, 0.35f) : 1;
        KPaint k = flat(in, &g->stroke, g->stroke_alpha * fade);
        k_canvas_stroke_path(in->canvas, p, m, &st, &k);
    }
    k_path_free(&cut);
    paint_end(in, s);
}

/* ---- colour -------------------------------------------------------------- */

void ink_set_color(Ink *ink, const float *c, int n) {
    ink->pattern = NULL;
    memset(ink->comps, 0, sizeof(ink->comps));
    memcpy(ink->comps, c, (size_t)K_CLAMP(n, 0, MAX_COMPS) * sizeof(float));
    if (ink->cs->kind != CS_PATTERN || ink->cs->base) ink->rgb = ink->cs->none ? 0 : cs_rgb(ink->cs, ink->comps);
}

void ink_set_space(Interp *in, Ink *ink, const Obj *cs) {
    CacheItem *item;
    float c[MAX_COMPS];
    ink->cs = cs_get(in->d, in->res, cs, &item);
    interp_hold(in, item);
    cs_default_color(ink->cs, c);
    ink_set_color(ink, c, MAX_COMPS);
}

/* ---- images -------------------------------------------------------------- */

void paint_image(Interp *in, const Obj *o) {
    static const float unit[4] = {0, 0, 1, 1};
    const GState *g = &in->gs;
    int w, h, level = 0;
    if (!paint_touches(in, unit, g->ctm, 1) || !image_size(in->d, o, &w, &h)) return;
    /* the coarsest version that still has more detail than the screen */
    float dw = K_MAX(hypotf(g->ctm.a, g->ctm.b), 1.0f), dh = K_MAX(hypotf(g->ctm.c, g->ctm.d), 1.0f);
    while (level < 10 && (float)(w >> (level + 1)) >= dw * 1.2f && (float)(h >> (level + 1)) >= dh * 1.2f) level++;
    CacheItem *item = NULL;
    Image *own = NULL;
    const Image *im;
    if (o->u.st->data) im = own = image_load(in->d, in->res, o, level);
    else im = image_get(in->d, in->res, o, level, &item);
    if (im && im->im) {
        /* image space has its first row at the top of the unit square */
        KMat m = k_mat_mul(k_mat(1, 0, 0, -1, 0, 1), g->ctm);
        KClipState s = paint_begin(in);
        interp_spend(in, (double)K_MIN(dw, 20000.0f) * K_MIN(dh, 20000.0f) / 4);
        if (!im->stencil) {
            k_canvas_draw_image(in->canvas, im->im, m, g->fill_alpha, g->blend);
        } else if (!g->fill.pattern) {
            KPaint p = flat(in, &g->fill, g->fill_alpha);
            k_canvas_draw_stencil(in->canvas, im->im, m, &p);
        } else {
            KClipState c = k_canvas_save(in->canvas);
            KCanvas shape = k_canvas_layer_begin(in->canvas);
            k_canvas_draw_image(&shape, im->im, m, 1, K_BLEND_NORMAL);
            k_canvas_clip_layer(in->canvas, &shape, 0);
            k_free(shape.px);
            if (!interp_nothing_visible(in)) pattern_paint(in, &g->fill, g->fill_alpha);
            k_canvas_restore(in->canvas, c);
        }
        paint_end(in, s);
    }
    image_free(own);
    cache_release(in->d, item);
}
