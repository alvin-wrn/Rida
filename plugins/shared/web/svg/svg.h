#ifndef WEB_SVG_H
#define WEB_SVG_H

#include "web/paint/paint.h"

/* Natural size of an <svg> element; 0 where the file does not say. */
void web_svg_size(const WebNode *svg, float *w, float *h, float *ratio);
int web_svg_view_box(const WebNode *svg, float v[4]);
void web_svg_extent(const WebNode *n, const float view[2], float size[2]); /* width and height, in a viewport of that size */
/* Draws it into the rectangle 0,0,w,h of the space `m` maps to the device. */
void web_svg_paint(Painter *p, const WebNode *svg, KMat m, float w, float h);

/* Effects written in the document and used on a box; m: the space they are written in. */
void web_svg_clip(Painter *p, const char *ref, KMat m, RectF box);
void web_svg_filter(Painter *p, const char *ref, KCanvas *layer, KMat m, RectF box);
/* Paints a <mask>; 0 if there is none by that name. `alpha`: its transparency counts, not its brightness. */
int web_svg_mask(Painter *p, const char *ref, KMat m, RectF box, int *alpha);

void web_svg_fonts(WebDoc *d);  /* fonts and shapes of the text: painting may not load anything */

#endif
