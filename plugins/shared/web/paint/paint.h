/* Painting of a finished layout. Nothing here changes the document. */
#ifndef WEB_PAINT_H
#define WEB_PAINT_H

#include "web/layout/box.h"

typedef struct Painter {
    const WebDoc *d;
    KCanvas *c;
    KMat m;          /* document pixels to device */
    float clip[4];   /* what is visible, in document pixels: x0 y0 x1 y1 */
    const volatile long *cancel;
    int depth;
    int ink_only;    /* just the letters, black: they are going to cut a background */
    int svg_depth, budget; /* of drawings */
    float vw, vh;    /* viewport of the drawing whose element has effects, else 0 */
} Painter;

typedef struct RectF { float x, y, w, h; } RectF;
typedef struct Corners { float rx[4], ry[4]; int any; } Corners; /* tl tr br bl */

void web_compute_ink(WebDoc *d);      /* ink.c: fills Box.ink */
void web_find_anchors(WebDoc *d);     /* query.c */

/* paint.c */
void web_painter_update(Painter *p);  /* after changing m or the canvas clip */
int web_painter_stop(const Painter *p);
KRect web_device_rect(const Painter *p, RectF r); /* snapped to whole pixels */
int web_is_straight(KMat m);          /* only scale and move */
void web_fill(Painter *p, RectF r, const KPaint *paint);
void web_paint_box(Painter *p, const Box *b, float x, float y);
static inline u32 web_color(CssColor c, const Style *s) { return c.current ? (s->color.v & 0xFFFFFF) | ((u32)(((c.v >> 24 ? c.v >> 24 : 255) * (s->color.v >> 24)) / 255) << 24) : c.v; }

/* A box with vertical text is decorated standing up, whatever way it was laid
 * out: until web_lay_down, use what is in here instead. */
typedef struct Upright {
    const Style *s;
    RectF r;
    const float *border, *pad;
    float sides[2][4];
    KMat was;
} Upright;
void web_stand_up(Painter *p, const Style *s, RectF r, const float *border, const float *pad, Upright *u);
void web_lay_down(Painter *p, const Upright *u);

/* effect.c: what is done to a box as a whole */
typedef struct Effect {
    KClipState save;
    KCanvas layer, *old;
    const Style *s;
    int on, layered;
    KMat m;          /* the space of the box, standing up */
    RectF box;
} Effect;
int web_has_effect(const Style *s);
/* box: border box; ink: everything it paints, in pixels. Returns 0 if nothing would show. */
int web_effect_begin(Painter *p, const Style *s, RectF box, const Box *b, KRect ink, Effect *e);
void web_effect_end(Painter *p, Effect *e);
void web_space(const Painter *p, KMat *m, RectF *box);
float web_filter_reach(const Style *s);  /* how far filters paint around, in pixels */

/* filter.c: on premultiplied pixels */
void web_fx_blur(u32 *px, int w, int h, float sx, float sy);
void web_fx_matrix(u32 *px, int n, const float m[20], int linear); /* rows of r g b a 1 */
void web_fx_color_matrix(int op, float v, float m[20]); /* FILTER_* */
void web_fx_shadow(u32 *px, int w, int h, float dx, float dy, float sigma, u32 color);

/* layout/shape.c */
void web_shape_path(KPath *out, const CssShape *s, const Style *st, RectF box, const float margin[4], const float border[4], const float pad[4]);

/* background.c */
Corners web_corners(const Style *s, float w, float h);
Corners web_inset_corners(Corners c, const float edge[4]);
void web_rounded(KPath *path, RectF r, const Corners *c);
/* box: border box; border, pad: used widths. `text`: box is a fragment. */
void web_paint_background(Painter *p, const Style *s, RectF box, const float border[4], const float pad[4], int text);
int web_clips_to_text(const Style *s);   /* part of the background is seen through the letters: `text` paints that part */
void web_paint_mask(Painter *p, const Style *s, RectF box, const float border[4], const float pad[4]); /* narrows the clip */
void web_paint_canvas(Painter *p, const Style *s, RectF page);
void web_paint_image_fit(Painter *p, const Style *s, const char *url, RectF content);
int web_gradient_paint(const CssImage *im, const Style *s, RectF area, KMat m, KPaint *out); /* free with web_gradient_free */
void web_gradient_free(KPaint *paint);

/* border.c */
void web_paint_border(Painter *p, const Style *s, RectF box, const float border[4], int cut); /* cut: bits of the sides where an inline box goes on in another line */
/* borderimage.c: 0 when there is no picture and the plain border is to be drawn */
int web_paint_border_image(Painter *p, const Style *s, RectF box, const float border[4], int cut);
float web_image_outset(const Style *s, const float border[4], int side);
void web_paint_edge(Painter *p, RectF line, int side, int style, u32 color);
void web_paint_outline(Painter *p, const Style *s, RectF box);
void web_paint_shadows(Painter *p, const Style *s, RectF box, const float border[4], int inset);

/* text.c */
void web_paint_text(Painter *p, const Box *block, const Frag *f, float x, float y);

/* math.c: bars, roots and large signs; x, y: corner of the box */
void web_paint_math(Painter *p, const Box *b, float x, float y);

#endif
