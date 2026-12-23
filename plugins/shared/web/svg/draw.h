/* What the parts of the SVG painter share. Private to web/svg. */
#ifndef WEB_SVG_DRAW_H
#define WEB_SVG_DRAW_H

#include "web/paint/paint.h"
#include "web/svg/svg.h"

typedef struct Svg {
    Painter *p;            /* p->c is the canvas in use */
    const WebDoc *d;
    float vw, vh;          /* size of the nearest viewport, for percentages */
    const Style *use, *home; /* inside a <use>: its style, and that of the place where the target was written */
    const Style *context;  /* inside a marker: what context-fill and context-stroke mean */
    KPath *collect;        /* shapes are gathered here, not painted */
    int black;             /* everything is black: it is going to cut something */
} Svg;

/* svg.c */
float svg_len(const Svg *s, const WebNode *n, const char *name, float basis, float fallback);
float svg_unit_length(const char *s, const char **end, float basis, float em);
int svg_numbers(const char *s, float *out, int max);
int svg_view_box(const WebNode *n, float v[4]);
KMat svg_fit(const WebNode *n, const float v[4], float w, float h, int *slice);
KMat svg_transform(const char *s);
const char *svg_href(const WebNode *n);
const WebNode *svg_find(const WebDoc *d, const char *ref); /* "#id", "url(#id)" or "file#id" in this document */
int svg_shape(const Svg *s, const WebNode *n, KPath *p);
void svg_children(Svg *s, const WebNode *n, KMat m);
void svg_element(Svg *s, const WebNode *n, KMat m);
void svg_contents(Svg *s, const WebNode *n, KMat m); /* without its transform and effects */
void svg_bounds(const Svg *s, const WebNode *n, float b[4]); /* x0 y0 x1 y1 in its own space, zeros if empty */
void svg_picture(Svg *s, const char *ref, RectF at, const WebNode *n, KMat m);
int svg_spend(Painter *p, int units);  /* 0 once the drawing has cost too much */
/* A rectangle given by x, y, width, height: fractions of the box or lengths. */
RectF svg_region(const Svg *s, const WebNode *n, const char *units, RectF box, float x, float y, float w, float h);

/* server.c: 1 when there is something to paint with */
int svg_paint(const Svg *s, const CssPaint *p, const Style *st, const KPath *path, KMat m, float alpha, KPaint *out);
void svg_release(KPaint *p);
void svg_draw_path(const Svg *s, const Style *st, const KPath *p, KMat m);

/* marker.c */
void svg_markers(Svg *s, const WebNode *n, const KPath *p, KMat m);

/* text.c */
void svg_text(Svg *s, const WebNode *n, KMat m);
void svg_shape_text(WebDoc *d);  /* while the document is being laid out */

#endif
