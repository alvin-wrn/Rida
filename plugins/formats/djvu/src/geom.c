/* From the page's own pixels to the CSS pixels the application works with. */
#include "djvu.h"

void page_css_size(const PageMeta *m, float *w, float *h) {
    float k = 96.0f / (float)m->dpi, a = (float)m->w * k, b = (float)m->h * k;
    *w = m->turns & 1 ? b : a;
    *h = m->turns & 1 ? a : b;
}

Box page_box(const PageMeta *m, double x0, double y0, double x1, double y1) {
    double k = 96.0 / m->dpi, l = x0, t = m->h - y1, r = x1, b = m->h - y0;
    double u0 = l, v0 = t, u1 = r, v1 = b;
    switch (m->turns) { /* counterclockwise: the top of the picture goes left, down, right */
    case 1: u0 = t, u1 = b, v0 = m->w - r, v1 = m->w - l; break;
    case 2: u0 = m->w - r, u1 = m->w - l, v0 = m->h - b, v1 = m->h - t; break;
    case 3: u0 = m->h - b, u1 = m->h - t, v0 = l, v1 = r; break;
    }
    Box o = {(float)(u0 * k), (float)(v0 * k), (float)((u1 - u0) * k), (float)((v1 - v0) * k)};
    return o;
}
