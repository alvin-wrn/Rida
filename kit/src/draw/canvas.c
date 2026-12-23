#include "kit/draw.h"

#include <math.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct KMask {
    volatile LONG refs;
    KRect r;
    u8 px[];
};

static KRect intersect(KRect a, KRect b) {
    KRect r = {K_MAX(a.x0, b.x0), K_MAX(a.y0, b.y0), K_MIN(a.x1, b.x1), K_MIN(a.y1, b.y1)};
    if (r.x1 < r.x0) r.x1 = r.x0;
    if (r.y1 < r.y0) r.y1 = r.y0;
    return r;
}

static int empty(KRect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }

static KMask *mask_new(KRect r) {
    KMask *m = k_alloc(sizeof(*m) + (size_t)(r.x1 - r.x0) * (size_t)(r.y1 - r.y0) + 1);
    m->refs = 1;
    m->r = r;
    return m;
}

static KMask *mask_ref(KMask *m) {
    if (m) InterlockedIncrement(&m->refs);
    return m;
}

static void mask_unref(KMask *m) {
    if (m && !InterlockedDecrement(&m->refs)) k_free(m);
}

static const u8 *mask_row(const KMask *m, int x, int y) {
    return m ? m->px + (size_t)(y - m->r.y0) * (size_t)(m->r.x1 - m->r.x0) + (x - m->r.x0) : NULL;
}

void k_canvas_init(KCanvas *c, u32 *px, int stride, int x, int y, int w, int h) {
    c->px = px;
    c->stride = stride;
    c->area.x0 = x;
    c->area.y0 = y;
    c->area.x1 = x + w;
    c->area.y1 = y + h;
    c->clip = c->area;
    c->mask = NULL;
}

void k_canvas_done(KCanvas *c) {
    mask_unref(c->mask);
    c->mask = NULL;
}

KClipState k_canvas_save(KCanvas *c) {
    KClipState s = {c->clip, mask_ref(c->mask)};
    return s;
}

void k_canvas_restore(KCanvas *c, KClipState s) {
    mask_unref(c->mask);
    c->clip = s.clip;
    c->mask = s.mask;
}

void k_canvas_clip_rect(KCanvas *c, KRect r) { c->clip = intersect(c->clip, r); }

static void mask_fill(void *ctx, int y, int x0, int x1, const u8 *cov) {
    KMask *m = ctx;
    memcpy((u8 *)mask_row(m, x0, y), cov, (size_t)(x1 - x0));
}

static void apply_mask(KCanvas *c, KMask *m) {
    if (c->mask) {
        int w = m->r.x1 - m->r.x0;
        for (int y = m->r.y0; y < m->r.y1; y++) {
            u8 *d = (u8 *)mask_row(m, m->r.x0, y);
            const u8 *s = mask_row(c->mask, m->r.x0, y);
            for (int i = 0; i < w; i++) d[i] = (u8)((d[i] * s[i] + 127) / 255);
        }
        mask_unref(c->mask);
    }
    c->mask = m;
    c->clip = m->r;
}

/* An axis-aligned rectangle whose edges sit on whole pixels needs no mask. */
static int as_rect(const KPath *p, KMat m, KRect *out) {
    if (p->npts < 4 || p->npts > 5 || !((m.b == 0 && m.c == 0) || (m.a == 0 && m.d == 0))) return 0;
    for (int i = 0; i < p->nverbs; i++)
        if (p->verbs[i] == K_CUBIC || (p->verbs[i] == K_MOVE && i)) return 0;
    const KPt *q = p->pts;
    if (p->npts == 5 && (q[4].x != q[0].x || q[4].y != q[0].y)) return 0;
    if (!((q[0].x == q[1].x && q[1].y == q[2].y && q[2].x == q[3].x && q[3].y == q[0].y) ||
          (q[0].y == q[1].y && q[1].x == q[2].x && q[2].y == q[3].y && q[3].x == q[0].x)))
        return 0;
    KPt a = k_mat_apply(m, q[0].x, q[0].y), b = k_mat_apply(m, q[2].x, q[2].y);
    float v[4] = {K_MIN(a.x, b.x), K_MIN(a.y, b.y), K_MAX(a.x, b.x), K_MAX(a.y, b.y)};
    int r[4];
    for (int i = 0; i < 4; i++) {
        v[i] = K_CLAMP(v[i], -1e8f, 1e8f);
        r[i] = (int)floorf(v[i] + 0.5f);
        if (fabsf(v[i] - (float)r[i]) > 0.02f) return 0;
    }
    out->x0 = r[0];
    out->y0 = r[1];
    out->x1 = r[2];
    out->y1 = r[3];
    return 1;
}

void k_canvas_clip_path(KCanvas *c, const KPath *p, KMat m, int evenodd) {
    KRect r;
    if (as_rect(p, m, &r)) {
        k_canvas_clip_rect(c, r);
        return;
    }
    float b[4];
    KPath t = {0};
    k_path_append(&t, p, m);
    int any = k_path_bounds(&t, b);
    KRect box = {0, 0, 0, 0};
    if (any) {
        box.x0 = (int)floorf(K_CLAMP(b[0], -1e8f, 1e8f));
        box.y0 = (int)floorf(K_CLAMP(b[1], -1e8f, 1e8f));
        box.x1 = (int)ceilf(K_CLAMP(b[2], -1e8f, 1e8f));
        box.y1 = (int)ceilf(K_CLAMP(b[3], -1e8f, 1e8f));
    }
    box = intersect(c->clip, box);
    if (empty(box)) {
        c->clip.x1 = c->clip.x0;
    } else {
        KMask *k = mask_new(box);
        k_raster_path(&t, k_mat_identity(), evenodd, box, mask_fill, k);
        apply_mask(c, k);
    }
    k_path_free(&t);
}

void k_canvas_clip_layer(KCanvas *c, const KCanvas *l, int luminosity) {
    KRect r = intersect(c->clip, l->area);
    c->clip = r;
    if (empty(r)) return;
    KMask *k = mask_new(r);
    u8 *d = k->px;
    for (int y = r.y0; y < r.y1; y++) {
        const u32 *s = l->px + (y - l->area.y0) * l->stride - l->area.x0;
        for (int x = r.x0; x < r.x1; x++) {
            u32 v = s[x];
            *d++ = (u8)(luminosity ? ((v >> 16 & 255) * 77 + (v >> 8 & 255) * 151 + (v & 255) * 28 + 128) >> 8 : v >> 24);
        }
    }
    apply_mask(c, k);
}

typedef struct Fill {
    KCanvas *c;
    const KPaint *paint;
    u32 solid, alpha;
    u32 *line;
} Fill;

static void fill_row(void *ctx, int y, int x0, int x1, const u8 *cov) {
    Fill *f = ctx;
    KCanvas *c = f->c;
    u32 *src = NULL;
    if (f->paint->shader) {
        src = f->line;
        f->paint->shader(f->paint->ctx, x0, y, x1 - x0, src);
    }
    k_blend_row(c->px + (ptrdiff_t)(y - c->area.y0) * c->stride + (x0 - c->area.x0), src, f->solid, cov,
                mask_row(c->mask, x0, y), x1 - x0, f->alpha, f->paint->blend);
}

static Fill fill_begin(KCanvas *c, const KPaint *p) {
    Fill f = {c, p, k_premul(p->color), (u32)(K_CLAMP(p->alpha, 0.0f, 1.0f) * 255 + 0.5f), NULL};
    if (p->shader) f.line = k_alloc((size_t)(c->clip.x1 - c->clip.x0 + 1) * sizeof(u32));
    return f;
}

void k_canvas_fill_rect(KCanvas *c, KRect r, const KPaint *p) {
    r = intersect(c->clip, r);
    if (empty(r)) return;
    Fill f = fill_begin(c, p);
    for (int y = r.y0; y < r.y1; y++) fill_row(&f, y, r.x0, r.x1, NULL);
    k_free(f.line);
}

void k_canvas_fill_path(KCanvas *c, const KPath *p, KMat m, int evenodd, const KPaint *paint) {
    KRect r;
    if (empty(c->clip)) return;
    if (as_rect(p, m, &r) && r.x1 > r.x0 && r.y1 > r.y0) {
        k_canvas_fill_rect(c, r, paint);
        return;
    }
    Fill f = fill_begin(c, paint);
    k_raster_path(p, m, evenodd, c->clip, fill_row, &f);
    k_free(f.line);
}

void k_canvas_stroke_path(KCanvas *c, const KPath *p, KMat m, const KStroke *s, const KPaint *paint) {
    float scale = k_mat_scale(m);
    if (!(scale > 0) || empty(c->clip)) return;
    KStroke t = *s;
    if (t.width * scale < 1) t.width = 1 / scale; /* hairlines stay visible */
    KPath o = {0};
    k_path_stroke(&o, p, &t, scale);
    k_canvas_fill_path(c, &o, m, 0, paint);
    k_path_free(&o);
}

/* ---- images ------------------------------------------------------------ */

static KImage *half_of(KImage *im) {
    if (im->half) return im->half;
    KImage *h = k_image_new((im->w + 1) / 2, (im->h + 1) / 2);
    if (!h) return im;
    h->opaque = im->opaque;
    for (int y = 0; y < h->h; y++) {
        const u32 *a = im->px + (size_t)(y * 2) * (size_t)im->w;
        const u32 *b = y * 2 + 1 < im->h ? a + im->w : a;
        u32 *d = h->px + (size_t)y * (size_t)h->w;
        for (int x = 0; x < h->w; x++) {
            int x0 = x * 2, x1 = x0 + 1 < im->w ? x0 + 1 : x0;
            u32 p = a[x0], q = a[x1], r = b[x0], s = b[x1];
            u32 rb = (p & 0xFF00FF) + (q & 0xFF00FF) + (r & 0xFF00FF) + (s & 0xFF00FF) + 0x20002;
            u32 ag = (p >> 8 & 0xFF00FF) + (q >> 8 & 0xFF00FF) + (r >> 8 & 0xFF00FF) + (s >> 8 & 0xFF00FF) + 0x20002;
            d[x] = (rb >> 2 & 0xFF00FF) | (ag << 6 & 0xFF00FF00);
        }
    }
    if (InterlockedCompareExchangePointer((void *volatile *)&im->half, h, NULL)) k_image_free(h);
    return im->half;
}

typedef struct ImageShader {
    const KImage *im;
    KMat inv; /* device to image pixels */
    int stencil;
    u32 color;
} ImageShader;

static u32 lerp_px(u32 a, u32 b, u32 t) { /* t in 0..256 */
    u32 rb = ((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8 & 0xFF00FF;
    u32 ag = ((a >> 8 & 0xFF00FF) * (256 - t) + (b >> 8 & 0xFF00FF) * t) & 0xFF00FF00;
    return rb | ag;
}

static void image_shader(void *ctx, int x, int y, int n, u32 *out) {
    const ImageShader *s = ctx;
    const KImage *im = s->im;
    KPt p = k_mat_apply(s->inv, (float)x + 0.5f, (float)y + 0.5f);
    double u = (p.x - 0.5) * 65536, v = (p.y - 0.5) * 65536;
    double du = s->inv.a * 65536.0, dv = s->inv.b * 65536.0;
    for (int i = 0; i < n; i++, u += du, v += dv) {
        i64 fu = (i64)u, fv = (i64)v;
        int ix = (int)(fu >> 16), iy = (int)(fv >> 16);
        u32 tx = (u32)(fu >> 8 & 255), ty = (u32)(fv >> 8 & 255);
        int x0 = K_CLAMP(ix, 0, im->w - 1), x1 = K_CLAMP(ix + 1, 0, im->w - 1);
        int y0 = K_CLAMP(iy, 0, im->h - 1), y1 = K_CLAMP(iy + 1, 0, im->h - 1);
        const u32 *a = im->px + (size_t)y0 * (size_t)im->w, *b = im->px + (size_t)y1 * (size_t)im->w;
        u32 c = lerp_px(lerp_px(a[x0], a[x1], tx), lerp_px(b[x0], b[x1], tx), ty);
        out[i] = s->stencil ? k_scale_px(s->color, c >> 24) : c;
    }
}

static void draw_image(KCanvas *c, KImage *im, KMat m, const KPaint *paint, int stencil) {
    if (!im || empty(c->clip)) return;
    /* pick the mip level closest above the size on screen */
    float w = hypotf(m.a, m.b), h = hypotf(m.c, m.d);
    while (im->w > 1 && im->h > 1 && (float)im->w > w * 1.6f && (float)im->h > h * 1.6f) {
        KImage *n = half_of(im);
        if (n == im) break;
        im = n;
    }
    /* Pages are often scanned or exported in strips: snapping upright images
     * outwards to whole pixels avoids hairline seams between them. */
    if (m.b == 0 && m.c == 0) {
        float x0 = K_MIN(m.e, m.e + m.a), x1 = K_MAX(m.e, m.e + m.a);
        float y0 = K_MIN(m.f, m.f + m.d), y1 = K_MAX(m.f, m.f + m.d);
        x0 = floorf(x0 + 0.02f), y0 = floorf(y0 + 0.02f), x1 = ceilf(x1 - 0.02f), y1 = ceilf(y1 - 0.02f);
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        m = k_mat(m.a < 0 ? x0 - x1 : x1 - x0, 0, 0, m.d < 0 ? y0 - y1 : y1 - y0, m.a < 0 ? x1 : x0, m.d < 0 ? y1 : y0);
    }
    KMat px = k_mat_mul(k_mat(1 / (float)im->w, 0, 0, 1 / (float)im->h, 0, 0), m);
    ImageShader s = {im, {0, 0, 0, 0, 0, 0}, stencil, k_premul(paint->color)};
    if (!k_mat_invert(px, &s.inv)) return;
    KPaint p = *paint;
    p.shader = image_shader;
    p.ctx = &s;
    KPath unit = {0};
    k_path_rect(&unit, 0, 0, 1, 1);
    k_canvas_fill_path(c, &unit, m, 0, &p);
    k_path_free(&unit);
}

void k_canvas_draw_image(KCanvas *c, KImage *im, KMat m, float alpha, KBlend blend) {
    KPaint p = k_solid(0xFFFFFFFF);
    p.alpha = alpha;
    p.blend = blend;
    draw_image(c, im, m, &p, 0);
}

void k_canvas_draw_stencil(KCanvas *c, KImage *im, KMat m, const KPaint *paint) { draw_image(c, im, m, paint, 1); }

/* ---- layers ------------------------------------------------------------ */

KCanvas k_canvas_layer_begin(const KCanvas *c) {
    KCanvas l;
    int w = K_MAX(c->clip.x1 - c->clip.x0, 0), h = K_MAX(c->clip.y1 - c->clip.y0, 0);
    k_canvas_init(&l, k_alloc((size_t)w * (size_t)h * sizeof(u32) + 4), w, c->clip.x0, c->clip.y0, w, h);
    return l;
}

void k_canvas_layer_end(KCanvas *c, KCanvas *l, float alpha, KBlend blend) {
    KRect r = intersect(c->clip, l->area);
    u32 a = (u32)(K_CLAMP(alpha, 0.0f, 1.0f) * 255 + 0.5f);
    for (int y = r.y0; y < r.y1 && r.x1 > r.x0; y++)
        k_blend_row(c->px + (ptrdiff_t)(y - c->area.y0) * c->stride + (r.x0 - c->area.x0),
                    l->px + (ptrdiff_t)(y - l->area.y0) * l->stride + (r.x0 - l->area.x0), 0, NULL,
                    mask_row(c->mask, r.x0, y), r.x1 - r.x0, a, blend);
    k_canvas_done(l);
    k_free(l->px);
    l->px = NULL;
}
