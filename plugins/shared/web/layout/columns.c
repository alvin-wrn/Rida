/* Multi-column blocks and ruby pairs. */
#include "web/layout/box.h"

/* Height of the content as one strip cut every `page_h` pixels. */
static float strip(Layout *L, Box *b, float w, float page_h) {
    Layout in = *L;
    Bfc f;
    memset(&f, 0, sizeof(f));
    in.page_h = page_h;
    in.notes_ok = 0;
    in.columns++;
    f.fy = page_h > 0 ? -web_inner_y(b) : -1;
    /* the context's origin is the border box, the strip starts at the content */
    if (page_h > 0) f.fy = 0;
    float px = b->pad[0], bo = b->border[0];
    b->pad[0] = b->border[0] = 0;
    float h = web_layout_flow(&in, b, w, -1, &f, 0, 0);
    h = K_MAX(h, web_float_bottom(&f));
    b->pad[0] = px;
    b->border[0] = bo;
    memset(&b->below, 0, sizeof(b->below));
    web_strut_add(&b->below, b->margin[2]);
    web_bfc_free(&f);
    L->budget = in.budget;
    return h;
}

static int slices_for(float h, float page_h) { return K_CLAMP((int)((h - 0.05f) / page_h) + 1, 1, 10000); }

float web_layout_columns(Layout *L, Box *b, float w, float cb_h, float fy) {
    const Style *s = b->style;
    Slices *c = b->slices;
    float gap = s->gap[1].kind == L_NORMAL ? s->font_size : K_MAX(css_px(s->gap[1], w), 0);
    int n = s->column_count;
    if (css_is_len(s->column_width)) {
        int fit = (int)K_CLAMP((w + gap) / (K_MAX(s->column_width.v, 1) + gap), 1, 1000);
        n = n > 0 ? K_MIN(n, fit) : fit;
    }
    n = K_CLAMP(n, 1, 100);
    if (L->columns > 1) n = 1; /* balancing lays the content out many times: not at every level */
    c->w = K_MAX((w - gap * (float)(n - 1)) / (float)n, 1);
    c->gap = gap;
    c->x = web_inner_x(b);
    c->y = web_inner_y(b);
    c->rtl = s->direction == DIR_RTL;
    if (n == 1) {
        c->n = 1;
        return c->h = strip(L, b, w, 0);
    }
    float whole = strip(L, b, c->w, 0), room = fy >= 0 && L->page_h > 0 ? web_page_left(L, fy) : 1e6f;
    if (cb_h >= 0) {
        c->h = K_MAX(cb_h, 10);
        c->n = slices_for(strip(L, b, c->w, c->h), c->h);
        return cb_h;
    }
    if (fy >= 0 && whole / (float)n > L->page_h) { /* would not fit on a page even so: one column */
        c->n = 1;
        c->w = w;
        return c->h = strip(L, b, w, 0);
    }
    (void)room;
    /* the lowest height that needs no more than n columns */
    float lo = whole / (float)n, hi = whole + 1;
    for (int i = 0; i < 12 && hi - lo > 1; i++) {
        float mid = i ? (lo + hi) / 2 : lo + s->font_size * 1.5f;
        if (mid >= hi) mid = (lo + hi) / 2;
        if (slices_for(strip(L, b, c->w, mid), mid) <= n) hi = mid;
        else lo = mid;
    }
    c->h = K_MAX(hi, 1);
    c->n = slices_for(strip(L, b, c->w, c->h), c->h);
    return c->h;
}

/* Base and annotation, centred on each other. The annotation may stick out of
 * the line's height: lines of text with and without ruby stay evenly spaced. */
void web_layout_ruby(Layout *L, Box *b) {
    Box *base = b->first, *note = base->next;
    float w[2] = {0, 0};
    int i = 0;
    for (Box *c = base; c; c = c->next, i++) {
        Place p = web_place();
        web_intrinsic(L, c);
        w[i] = p.force_w = c->max_w;
        web_layout_box(L, c, c->max_w, &p);
    }
    b->w = K_MAX(w[0], w[1]);
    if (note && w[1] > w[0] && w[1] < w[0] + note->style->font_size) b->w = w[0] + (w[1] - w[0]) * 0.5f; /* overhangs a little */
    base->x = (b->w - w[0]) / 2;
    base->y = 0;
    b->h = base->h;
    if (!note) return;
    note->x = (b->w - w[1]) / 2;
    float asc, desc, gap;
    web_font_extent(L->d, base->style, &asc, &desc, &gap);
    float top = web_box_baseline(base, 0) - base->style->font_size * 0.88f;
    if (b->style->ruby_under) note->y = web_box_baseline(base, 0) + base->style->font_size * 0.14f;
    else note->y = top - note->h;
    /* spread a short annotation over its base, as is usual in Japanese */
    if (note->lines && note->inl && note->inl->nlines == 1 && w[0] > w[1] && note->inl->natoms > 1) {
        Inline *in = note->inl;
        int n = 0, cjk = 1;
        for (int k = 0; k < in->natoms; k++) {
            if (in->atoms[k].type != ATOM_GLYPH) continue;
            n++;
            cjk &= (in->atoms[k].flags & AF_CJK) != 0;
        }
        if (cjk && n > 1 && in->nfrags == 1) {
            float add = (w[0] - w[1]) / (float)n;
            in->frags[0].cjk_add = add;
            in->frags[0].w += add * (float)(n - 1);
            in->frags[0].x = 0;
            note->w = in->frags[0].w;
            note->x = (b->w - note->w) / 2;
        }
    }
}
