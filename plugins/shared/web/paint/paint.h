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
static inline u32 web_color(CssColor c, const Style *s) { return c.current ? (s->color.v & 0xFFFFFF) | ((u32)(((c.v >> 24 ? c.v >> 24 : 255) * (s->color.v >> 24)) / 255) << 24) : c.v; }

/* background.c */
Corners web_corners(const Style *s, float w, float h);
Corners web_inset_corners(Corners c, const float edge[4]);
void web_rounded(KPath *path, RectF r, const Corners *c);
/* box: border box; border, pad: used widths. `text`: box is a fragment. */
void web_paint_background(Painter *p, const Style *s, RectF box, const float border[4], const float pad[4]);
void web_paint_canvas(Painter *p, const Style *s, RectF page);
void web_paint_image_fit(Painter *p, const Box *b, const char *url, RectF content);
int web_gradient_paint(const CssImage *im, const Style *s, RectF area, KMat m, KPaint *out); /* free with web_gradient_free */
void web_gradient_free(KPaint *paint);

/* border.c */
void web_paint_border(Painter *p, const Style *s, RectF box, const float border[4], int left, int right);
void web_paint_edge(Painter *p, RectF line, int side, int style, u32 color);
void web_paint_outline(Painter *p, const Style *s, RectF box);
void web_paint_shadows(Painter *p, const Style *s, RectF box, const float border[4], int inset);

/* text.c */
void web_paint_text(Painter *p, const Box *block, const Frag *f, float x, float y);

#endif
