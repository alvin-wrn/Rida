#ifndef WEB_SVG_H
#define WEB_SVG_H

#include "web/layout/box.h"

/* Natural size of an <svg> element; 0 where the file does not say. */
void web_svg_size(const WebNode *svg, float *w, float *h, float *ratio);
/* Draws it into the rectangle 0,0,w,h of the space `m` maps to the device. */
void web_svg_paint(const WebDoc *d, const WebNode *svg, KCanvas *c, KMat m, float w, float h);

void web_svg_fonts(WebDoc *d);

#endif
