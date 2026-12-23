/* 2D geometry and software rendering. Device space is y-down. */
#ifndef KIT_DRAW_H
#define KIT_DRAW_H

#include "kit/base.h"

/* ---- matrices: x' = a*x + c*y + e ; y' = b*x + d*y + f ---- */

typedef struct KPt { float x, y; } KPt;
typedef struct KMat { float a, b, c, d, e, f; } KMat;

static inline KMat k_mat(float a, float b, float c, float d, float e, float f) {
    KMat m = {a, b, c, d, e, f};
    return m;
}
static inline KMat k_mat_identity(void) { return k_mat(1, 0, 0, 1, 0, 0); }
/* Applies `m` first and `n` after it. */
static inline KMat k_mat_mul(KMat m, KMat n) {
    return k_mat(m.a * n.a + m.b * n.c, m.a * n.b + m.b * n.d, m.c * n.a + m.d * n.c, m.c * n.b + m.d * n.d,
                 m.e * n.a + m.f * n.c + n.e, m.e * n.b + m.f * n.d + n.f);
}
static inline KPt k_mat_apply(KMat m, float x, float y) {
    KPt p = {m.a * x + m.c * y + m.e, m.b * x + m.d * y + m.f};
    return p;
}
int k_mat_invert(KMat m, KMat *out);  /* 0 if singular */
float k_mat_scale(KMat m);            /* mean scale factor */

/* ---- paths (src/draw/path.c, svgpath.c, stroke.c) ---- */

typedef enum { K_MOVE, K_LINE, K_CUBIC, K_CLOSE } KVerb;
typedef struct KPath {
    u8 *verbs;
    int nverbs, cverbs;
    KPt *pts; /* MOVE 1, LINE 1, CUBIC 3, CLOSE 0 */
    int npts, cpts;
} KPath;
void k_path_reset(KPath *p); /* keeps the memory */
void k_path_free(KPath *p);
void k_path_move(KPath *p, float x, float y);
void k_path_line(KPath *p, float x, float y);
void k_path_quad(KPath *p, float x1, float y1, float x, float y);
void k_path_cubic(KPath *p, float x1, float y1, float x2, float y2, float x, float y);
void k_path_close(KPath *p);
void k_path_rect(KPath *p, float x, float y, float w, float h);
/* Elliptical corners: tl, tr, br, bl. */
void k_path_round_rect(KPath *p, float x, float y, float w, float h, const float rx[4], const float ry[4]);
void k_path_ellipse(KPath *p, float cx, float cy, float rx, float ry);
void k_path_append(KPath *dst, const KPath *src, KMat m);
int k_path_bounds(const KPath *p, float out[4]); /* x0,y0,x1,y1; 0 if empty */
int k_path_svg(KPath *p, const char *d);         /* SVG path data, all commands */

typedef enum { K_CAP_BUTT, K_CAP_ROUND, K_CAP_SQUARE } KCap;
typedef enum { K_JOIN_MITER, K_JOIN_ROUND, K_JOIN_BEVEL } KJoin;
typedef struct KStroke {
    float width, miter; /* miter 0 = 10 */
    KCap cap;
    KJoin join;
    const float *dash; /* NULL = solid */
    int ndash;
    float phase;
} KStroke;
/* Appends to `out` an outline to be filled with the non-zero rule. `scale` is
 * the scale it will be drawn at, used to choose curve precision. */
void k_path_stroke(KPath *out, const KPath *in, const KStroke *s, float scale);

/* ---- images (src/image/) ---- */

/* Premultiplied 0xAARRGGBB. */
typedef struct KImage KImage;
struct KImage {
    int w, h;
    u32 *px;
    int opaque;
    KImage *volatile half; /* lazily built mip level */
};
KImage *k_image_new(int w, int h); /* NULL if the size is unreasonable */
void k_image_free(KImage *im);
/* PNG, JPEG, GIF (first frame), BMP, by content. */
KImage *k_image_decode(const u8 *data, size_t n);
int k_image_probe(const u8 *data, size_t n, int *w, int *h); /* header only */
/* From now on WebP as well (animations: first frame), lossy, lossless and with
 * alpha. Only the programs that call this carry the decoder. */
void k_image_use_webp(void);
/* Raw 8-bit interleaved samples: 1, 3 (RGB) or 4 (CMYK, 0 = no ink) components.
 * `color_transform`: -1 = as the file says, 0/1 = PDF ColorTransform override. */
u8 *k_jpeg_decode(const u8 *data, size_t n, int color_transform, int *w, int *h, int *comps);

/* ---- canvas (src/draw/raster.c, canvas.c, blend.c) ---- */

typedef enum {
    K_BLEND_NORMAL, K_BLEND_MULTIPLY, K_BLEND_SCREEN, K_BLEND_OVERLAY, K_BLEND_DARKEN, K_BLEND_LIGHTEN,
    K_BLEND_COLOR_DODGE, K_BLEND_COLOR_BURN, K_BLEND_HARD_LIGHT, K_BLEND_SOFT_LIGHT, K_BLEND_DIFFERENCE,
    K_BLEND_EXCLUSION, K_BLEND_HUE, K_BLEND_SATURATION, K_BLEND_COLOR, K_BLEND_LUMINOSITY
} KBlend;

/* Writes `n` premultiplied pixels for device pixels (x..x+n, y). */
typedef void (*KShaderFn)(void *ctx, int x, int y, int n, u32 *out);

typedef struct KPaint {
    u32 color;        /* 0xAARRGGBB, NOT premultiplied; ignored with a shader */
    KShaderFn shader;
    void *ctx;
    float alpha;      /* extra opacity, 1 = none (0 is honoured) */
    KBlend blend;
} KPaint;
static inline KPaint k_solid(u32 argb) {
    KPaint p = {argb, NULL, NULL, 1.0f, K_BLEND_NORMAL};
    return p;
}

typedef struct KMask KMask; /* immutable, reference counted coverage */
typedef struct KRect { int x0, y0, x1, y1; } KRect;

/* Draws into device pixels [x, x+w) x [y, y+h); px points at (x, y).
 * A canvas is a plain value: copy `clip`+`mask` to save and restore clipping
 * (see k_canvas_save / k_canvas_restore). */
typedef struct KCanvas {
    u32 *px;
    int stride;
    KRect area; /* what px covers */
    KRect clip; /* always inside area */
    KMask *mask;
} KCanvas;
typedef struct KClipState { KRect clip; KMask *mask; } KClipState;

void k_canvas_init(KCanvas *c, u32 *px, int stride, int x, int y, int w, int h);
void k_canvas_done(KCanvas *c); /* releases the mask, not the pixels */
KClipState k_canvas_save(KCanvas *c);
void k_canvas_restore(KCanvas *c, KClipState s); /* consumes s */
void k_canvas_clip_rect(KCanvas *c, KRect r);
void k_canvas_clip_path(KCanvas *c, const KPath *p, KMat m, int evenodd);
/* Multiplies the clip by the luminosity (or alpha) of a canvas-shaped layer. */
void k_canvas_clip_layer(KCanvas *c, const KCanvas *layer, int luminosity);

void k_canvas_fill_rect(KCanvas *c, KRect r, const KPaint *p);
void k_canvas_fill_path(KCanvas *c, const KPath *p, KMat m, int evenodd, const KPaint *paint);
void k_canvas_stroke_path(KCanvas *c, const KPath *p, KMat m, const KStroke *s, const KPaint *paint);
/* `m` maps the unit square (0,0 = top-left of the image) to device space. */
void k_canvas_draw_image(KCanvas *c, KImage *im, KMat m, float alpha, KBlend blend);
/* Fills the image as a colour stencil: only its alpha is used. */
void k_canvas_draw_stencil(KCanvas *c, KImage *im, KMat m, const KPaint *paint);

/* Transparency layers: begin gives a cleared canvas over the current clip, end
 * composites it and frees it. */
KCanvas k_canvas_layer_begin(const KCanvas *c);
void k_canvas_layer_end(KCanvas *c, KCanvas *layer, float alpha, KBlend blend);

/* Coverage of a path as 8-bit alpha, for glyph atlases and icons. */
void k_raster_alpha(const KPath *p, KMat m, int evenodd, u8 *dst, int w, int h, int stride);

/* Shared scan converter. Calls `row` for every line with coverage inside clip. */
typedef void (*KRowFn)(void *ctx, int y, int x0, int x1, const u8 *cov);
void k_raster_path(const KPath *p, KMat m, int evenodd, KRect clip, KRowFn row, void *ctx);
void k_blend_row(u32 *dst, const u32 *src, u32 solid, const u8 *cov, const u8 *mask, int n, u32 alpha, KBlend mode);

static inline u32 k_premul(u32 c) {
    u32 a = c >> 24, rb = (c & 0xFF00FF) * a + 0x800080, g = (c >> 8 & 0xFF) * a + 0x80;
    rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
    g = (g + (g >> 8)) >> 8 & 0xFF;
    return a << 24 | rb | g << 8;
}

/* Multiplies a premultiplied pixel by a/255. */
static inline u32 k_scale_px(u32 c, u32 a) {
    u32 rb = (c & 0xFF00FF) * a + 0x800080, ag = (c >> 8 & 0xFF00FF) * a + 0x800080;
    rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
    ag = (ag + (ag >> 8 & 0xFF00FF)) & 0xFF00FF00;
    return rb | ag;
}

#endif
