/* Multi-column blocks and ruby pairs. */
#include "web/layout/box.h"

/* Height of the content as one strip cut in slices; NULL = in one piece, on
 * the pages of the document when it starts at `fy` >= 0. */
static float strip(Layout *L, Box *b, float w, const Rows *rows, float fy) {
    Layout in = *L;
    Bfc f;
    memset(&f, 0, sizeof(f));
    f.fy = fy;
    if (rows) {
        in.page_h = K_MAX(rows->first, K_MAX(rows->mid, rows->last));
        in.rows = rows;
        f.fy = 0;
    } else if (fy < 0) {
        in.page_h = 0;
    }
    in.notes_ok = 0;
    in.columns++;
    /* the context's origin is the border box, the strip starts at the content */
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

static int slices_for(Layout *L, Box *b, float w, const Rows *rows) {
    Layout in = *L;
    in.page_h = K_MAX(rows->first, K_MAX(rows->mid, rows->last));
    in.rows = rows;
    float h = strip(L, b, w, rows, 0);
    return K_CLAMP(web_page_of(&in, h - 0.05f) + 1, 1, 10000);
}

/* The lowest last row with which everything fits in its columns. */
static void balance(Layout *L, Box *b, float w, Rows *rows, float *last, float lo, float hi) {
    int most = rows->n * rows->per;
    for (int i = 0; i < 12 && hi - lo > 1; i++) {
        float mid = i ? (lo + hi) / 2 : lo + b->style->font_size * 1.5f;
        if (mid >= hi) mid = (lo + hi) / 2;
        *last = mid;
        if (slices_for(L, b, w, rows) <= most) hi = mid;
        else lo = mid;
    }
    *last = K_MAX((float)(int)hi, 1); /* what is asked for is often a whole number */
    if (*last < hi && slices_for(L, b, w, rows) > most) *last = K_MAX(hi, 1);
}

int web_slice_at(const Slices *s, float y) {
    if (s->n <= 1) return 0;
    if (s->mirror > 0) y = s->mirror - y - 0.02f;
    Layout L;
    memset(&L, 0, sizeof(L));
    L.page_h = 1;
    L.rows = &s->rows;
    return K_CLAMP(web_page_of(&L, y + 0.01f), 0, s->n - 1);
}

Slice web_slice(const Slices *s, int k) {
    const Rows *r = &s->rows;
    int per = K_MAX(r->per, 1), row = r->n ? K_MIN(k / per, r->n - 1) : k / per, col = k - row * per;
    Slice q = {s->x + (float)(s->rtl ? -col : col) * (s->w + s->gap), s->y, 0, r->first};
    if (row) {
        q.h = row == r->n - 1 ? r->last : r->mid;
        q.y += s->next + (float)(row - 1) * r->mid;
        q.from = (r->first + (float)(row - 1) * r->mid) * (float)per;
    }
    q.from += (float)col * q.h;
    if (s->mirror > 0) q.from = s->mirror - q.from - q.h, q.y = s->mirror - q.y - q.h;
    return q;
}

float web_layout_columns(Layout *L, Box *b, float w, float cb_h, float fy) {
    const Style *s = b->style;
    Slices *c = b->slices;
    Rows *r = &c->rows;
    float gap = s->gap[1].kind == L_NORMAL ? s->font_size : K_MAX(css_px(s->gap[1], w), 0);
    int n = s->column_count, paged = fy >= 0 && L->page_h > 0;
    if (css_is_len(s->column_width)) {
        int fit = (int)K_CLAMP((w + gap) / (K_MAX(s->column_width.v, 1) + gap), 1, 1000);
        n = n > 0 ? K_MIN(n, fit) : fit;
    }
    n = K_CLAMP(n, 1, 100);
    if (L->columns > 1) n = 1; /* balancing lays the content out many times: not at every level */
    c->w = K_MAX((w - gap * (float)(n - 1)) / (float)n, 1);
    c->gap = gap;
    c->rtl = s->direction == DIR_RTL;
    c->x = web_inner_x(b) + (c->rtl ? w - c->w : 0);
    c->y = web_inner_y(b);
    memset(r, 0, sizeof(*r));
    r->n = 1;
    r->per = n;
    if (n == 1) {
        c->n = 1;
        return r->first = strip(L, b, w, NULL, paged ? fy : -1);
    }
    float whole = strip(L, b, c->w, NULL, -1), low = whole / (float)n;
    if (cb_h >= 0) {
        r->first = K_MAX(cb_h, 10);
        if (!s->column_fill_auto && low < r->first && slices_for(L, b, c->w, r) <= n) balance(L, b, c->w, r, &r->first, low, r->first);
        c->n = slices_for(L, b, c->w, r);
        r->per = K_MAX(n, c->n); /* those that do not fit go on beside the box */
        return cb_h;
    }
    float room = paged ? web_page_left(L, fy) : 0;
    r->first = K_MAX(room, 1);
    if (!paged || (low < room && slices_for(L, b, c->w, r) <= n)) {
        if (!paged || !s->column_fill_auto) balance(L, b, c->w, r, &r->first, low, paged ? room : whole + 1);
        c->n = slices_for(L, b, c->w, r);
        r->per = K_MAX(n, c->n);
        return r->first;
    }
    /* one row on each page, the last one balanced */
    c->next = web_page_start(L, web_page_of(L, fy) + 1) - fy;
    r->mid = L->page_h;
    r->n = 0;
    int rows = (slices_for(L, b, c->w, r) + n - 1) / n;
    r->n = rows = K_CLAMP(rows, 2, 10000);
    r->last = r->mid;
    if (!s->column_fill_auto) balance(L, b, c->w, r, &r->last, 1, r->mid);
    c->n = slices_for(L, b, c->w, r);
    Slice end = web_slice(c, c->n - 1);
    return end.y + end.h - c->y;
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
    if (b->style->ruby_under != b->flip) note->y = web_box_baseline(base, 0) + base->style->font_size * 0.14f;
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
