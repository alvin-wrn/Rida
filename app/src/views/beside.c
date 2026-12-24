#include "views/beside.h"

#define GAP 12.0f
#define SIDES 6

static float within(float v, float from, float size, float room) { return K_MAX(K_MIN(v, from + room - size), from); }

static float common(float a, float an, float b, float bn) { return K_MAX(K_MIN(a + an, b + bn) - K_MAX(a, b), 0); }

static R place(int side, R page, R a, float w, float h) {
    float middle = a.x + (a.w - w) / 2;
    switch (side) {
    case 0: return r_make(page.x + page.w + GAP, a.y, w, h);
    case 1: return r_make(page.x - GAP - w, a.y, w, h);
    case 2: return r_make(middle, a.y + a.h + GAP, w, h);
    case 3: return r_make(middle, a.y - GAP - h, w, h);
    case 4: return r_make(a.x + a.w + GAP, a.y, w, h);
    default: return r_make(a.x - GAP - w, a.y, w, h);
    }
}

R beside(R view, R page, R about, float w, float h, int *side) {
    R best = {0, 0, 0, 0};
    float least = -1;
    int chosen = 0;
    /* what can be seen of it; if nothing can, the edge that it is behind */
    float x0 = K_CLAMP(about.x, view.x, view.x + view.w), x1 = K_CLAMP(about.x + about.w, view.x, view.x + view.w);
    float y0 = K_CLAMP(about.y, view.y, view.y + view.h), y1 = K_CLAMP(about.y + about.h, view.y, view.y + view.h);
    R a = r_make(x0, y0, x1 - x0, y1 - y0);
    for (int i = -1; i < SIDES; i++) {
        int s = i < 0 ? *side : i;
        if (s < 0) continue;
        R p = place(s, page, a, w, h);
        p.x = within(p.x, view.x, w, view.w);
        p.y = within(p.y, view.y, h, view.h);
        /* a margin has to be free of the whole page, not only of this part */
        float over = s < 2 && common(p.x, w, page.x, page.w) > 0 ? -1 : common(p.x, w, a.x, a.w) * common(p.y, h, a.y, a.h);
        if (over < 0) continue;
        if (least < 0 || over < least) best = p, least = over, chosen = s;
        if (over == 0) break;
    }
    *side = chosen;
    return best;
}
