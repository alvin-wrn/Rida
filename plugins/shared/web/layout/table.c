/* Tables: grid, column widths, rows, spans, collapsed borders, page breaks. */
#include "web/layout/box.h"

#define MAX_COLS 1000

typedef struct Col { float min, max, fixed, pct, w; } Col;

/* ---- grid ---------------------------------------------------------------------- */

static void add_group(Table *t, Box *g, int pass, int *n) {
    int kind = g->style->display == DISP_HEADER_GROUP ? 0 : g->style->display == DISP_FOOTER_GROUP ? 2 : 1;
    if (kind != pass) return;
    for (Box *r = g->first; r; r = r->next) {
        if (r->type != BOX_ROW) continue;
        if (t->row_box) t->row_box[*n] = r;
        (*n)++;
    }
}

static void each_group(Table *t, Box *b, int *n) {
    for (int pass = 0; pass < 3; pass++) {
        for (Box *g = b->first; g; g = g->next)
            if (g->type == BOX_ROW_GROUP) add_group(t, g, pass, n);
        if (!pass) t->header_rows = *n;
    }
}

static int border_rank(int style) {
    static const u8 rank[] = {0, 9, 7, 8, 5, 6, 3, 4, 1, 2}; /* by BS_*: hidden, double, solid, dashed, dotted, ridge... */
    return style < K_COUNT(rank) ? rank[style] : 0;
}

/* The stronger of two borders that meet; `a` wins ties. */
static Edge stronger(Edge a, const Style *s, int side) {
    if (!s) return a;
    Edge b = {s->border_width[side].v, s->border_style[side], s->border_color[side], s};
    if (a.style == BS_HIDDEN) return a;
    if (b.style == BS_HIDDEN) {
        b.w = 0;
        return b;
    }
    if (b.w > a.w || (b.w == a.w && b.w > 0 && border_rank(b.style) > border_rank(a.style))) return b;
    return a;
}

static const Box *cell_at(const Table *t, int r, int c) {
    if (r < 0 || c < 0 || r >= t->rows || c >= t->cols) return NULL;
    int i = t->grid[(size_t)r * (size_t)t->cols + (size_t)c];
    return i ? t->cells[i - 1] : NULL;
}

static const Style *column_style(const Table *t, int c) {
    int at = 0;
    for (int i = 0; i < t->ncolumns; i++) {
        at += t->columns[i].span;
        if (c < at) return t->columns[i].style;
    }
    return NULL;
}

static void collapse(Box *b) {
    Table *t = b->table;
    static const int across[4] = {2, 3, 0, 1};
    for (int i = 0; i < t->ncells; i++) {
        Box *c = t->cells[i];
        Cell *k = c->cell;
        int r1 = k->row + k->rowspan, c1 = k->col + k->colspan;
        for (int side = 0; side < 4; side++) {
            Edge e = {0, BS_NONE, {0, 0}, c->style};
            const Box *o = side == 0 ? cell_at(t, k->row - 1, k->col) : side == 1 ? cell_at(t, k->row, c1)
                         : side == 2 ? cell_at(t, r1, k->col) : cell_at(t, k->row, k->col - 1);
            /* the cell above or to the left has priority, whichever side looks */
            if (o && (side == 0 || side == 3)) e = stronger(e, o->style, across[side]);
            e = stronger(e, c->style, side);
            if (o && (side == 1 || side == 2)) e = stronger(e, o->style, across[side]);
            if (!(side & 1)) {
                const Box *in = t->row_box[side ? r1 - 1 : k->row];
                const Box *out = side ? (r1 < t->rows ? t->row_box[r1] : NULL) : k->row ? t->row_box[k->row - 1] : NULL;
                e = stronger(e, in->style, side);
                if (out) e = stronger(e, out->style, across[side]);
                if (!out || out->parent != in->parent) {
                    e = stronger(e, in->parent->style, side);
                    if (out) e = stronger(e, out->parent->style, across[side]);
                }
                if (!out) e = stronger(e, b->style, side);
            } else {
                e = stronger(e, column_style(t, side == 1 ? c1 - 1 : k->col), side);
                if (side == 1 ? c1 >= t->cols : !k->col) e = stronger(e, b->style, side);
                else e = stronger(e, column_style(t, side == 1 ? c1 : k->col - 1), across[side]);
            }
            k->edge[side] = e;
            if (side == 0 ? !k->row : side == 1 ? c1 >= t->cols : side == 2 ? r1 >= t->rows : !k->col)
                t->edge[side] = K_MAX(t->edge[side], e.w / 2);
        }
    }
}

static void make_grid(Layout *L, Box *b) {
    Table *t = b->table;
    int n = 0;
    if (t->row_box) return;
    KArena *a = &L->d->arena;
    each_group(t, b, &n);
    t->row_box = k_arena_alloc(a, (size_t)(n + 1) * sizeof(Box *));
    t->rows = n;
    n = 0;
    each_group(t, b, &n);

    int busy[MAX_COLS] = {0}, cols = 0; /* rows still covered by a cell from above */
    for (int i = 0; i < t->ncolumns; i++) cols += t->columns[i].span;
    cols = K_MIN(cols, MAX_COLS);
    for (int r = 0; r < t->rows; r++) {
        int col = 0, group_left = 0;
        for (int k = r; k < t->rows && t->row_box[k]->parent == t->row_box[r]->parent; k++) group_left++;
        for (Box *c = t->row_box[r]->first; c; c = c->next) {
            if (!c->cell) continue;
            while (col < MAX_COLS && busy[col] > 0) col++;
            if (col >= MAX_COLS) break;
            Cell *k = c->cell;
            if (!k->rowspan || k->rowspan > group_left) k->rowspan = group_left;
            k->colspan = K_MIN(k->colspan, MAX_COLS - col);
            k->row = r;
            k->col = col;
            for (int i = 0; i < k->colspan; i++) busy[col + i] = K_MAX(busy[col + i], k->rowspan);
            col += k->colspan;
            cols = K_MAX(cols, col);
            K_PUSH(t->cells, t->ncells, t->ccells, c);
        }
        for (int i = 0; i < cols; i++) busy[i] -= busy[i] > 0;
    }
    /* a cell may claim many more columns than there are */
    int real = 0;
    for (int i = 0; i < t->ncells; i++) real = K_MAX(real, t->cells[i]->cell->col + 1);
    for (int i = 0; i < t->ncells; i++) {
        Cell *k = t->cells[i]->cell;
        if (k->colspan == 1) real = K_MAX(real, k->col + 1);
    }
    int widest = 0;
    for (int i = 0; i < t->ncells; i++) widest = K_MAX(widest, t->cells[i]->cell->col + K_MIN(t->cells[i]->cell->colspan, 64));
    t->cols = K_MAX(K_MIN(cols, widest), real);
    for (int i = 0; i < t->ncells; i++) t->cells[i]->cell->colspan = K_MIN(t->cells[i]->cell->colspan, t->cols - t->cells[i]->cell->col);
    t->col_x = k_arena_alloc(a, (size_t)(t->cols + 1) * sizeof(float));
    t->col_w = k_arena_alloc(a, (size_t)(t->cols + 1) * sizeof(float));
    if ((i64)t->rows * t->cols > 2000000) return;
    t->grid = k_arena_alloc(a, (size_t)t->rows * (size_t)t->cols * sizeof(int) + 1);
    for (int i = 0; i < t->ncells; i++) {
        const Cell *k = t->cells[i]->cell;
        for (int r = k->row; r < k->row + k->rowspan; r++)
            for (int c = k->col; c < k->col + k->colspan; c++) t->grid[(size_t)r * (size_t)t->cols + (size_t)c] = i + 1;
    }
    if (b->style->border_collapse) collapse(b);
}

/* ---- columns ------------------------------------------------------------------------- */

static float spacing(const Box *b, int axis) {
    return b->style->border_collapse ? 0 : K_MAX(css_px(b->style->border_spacing[axis], 0), 0);
}

static void want(Col *c, const Style *s, float edges) {
    if (!css_is_len(s->width)) return;
    if (s->width.kind == L_LEN && s->width.pct > 0) c->pct = K_MAX(c->pct, s->width.pct);
    else if (!css_has_pct(s->width)) c->fixed = K_MAX(c->fixed, s->width.v + (s->box_sizing == BOX_BORDER ? 0 : edges));
}

static void measure_columns(Layout *L, Box *b, Col *v, int fixed) {
    Table *t = b->table;
    int at = 0;
    for (int i = 0; i < t->ncolumns; i++)
        for (int k = 0; k < t->columns[i].span && at < t->cols; k++, at++) want(&v[at], t->columns[i].style, 0);
    for (int i = 0; i < t->ncells; i++) {
        Box *c = t->cells[i];
        const Cell *k = c->cell;
        if (fixed && k->row) continue;
        if (k->colspan != 1) continue;
        web_resolve_edges(c, 0);
        want(&v[k->col], c->style, web_edges(c, 0));
        if (fixed) continue;
        web_intrinsic(L, c);
        v[k->col].min = K_MAX(v[k->col].min, c->min_w);
        v[k->col].max = K_MAX(v[k->col].max, c->max_w);
    }
    for (int i = 0; i < t->cols; i++) {
        if (v[i].fixed > 0) v[i].max = v[i].fixed = K_MAX(v[i].fixed, v[i].min);
        v[i].max = K_MAX(v[i].max, v[i].min);
    }
    /* cells over several columns: widen them in proportion */
    float gap = spacing(b, 0);
    for (int i = 0; i < t->ncells; i++) {
        Box *c = t->cells[i];
        const Cell *k = c->cell;
        if (k->colspan < 2 || (fixed && k->row)) continue;
        Col w = {0, 0, 0, 0, 0}, sum = {0, 0, 0, 0, 0};
        web_resolve_edges(c, 0);
        want(&w, c->style, web_edges(c, 0));
        if (!fixed) web_intrinsic(L, c);
        for (int j = k->col; j < k->col + k->colspan; j++) {
            sum.min += v[j].min;
            sum.max += v[j].max;
            sum.pct += v[j].pct;
            sum.fixed += v[j].fixed > 0;
        }
        float inner = gap * (float)(k->colspan - 1), n = (float)k->colspan;
        float more_min = (fixed ? 0 : c->min_w) - inner - sum.min, more_max = K_MAX(fixed ? 0 : c->max_w, w.fixed) - inner - sum.max;
        for (int j = k->col; j < k->col + k->colspan; j++) {
            float share = sum.max > 0 ? v[j].max / sum.max : 1 / n;
            if (more_min > 0) v[j].min += more_min * share;
            if (more_max > 0) v[j].max += more_max * share;
            if (w.pct > sum.pct && !v[j].pct) v[j].pct = (w.pct - sum.pct) * share;
            if (fixed && w.fixed > 0 && !v[j].fixed) v[j].fixed = (w.fixed - inner) / n;
            v[j].max = K_MAX(v[j].max, v[j].min);
        }
    }
}

/* Spreads `room` over the columns. */
static void share_out(Col *v, int n, float room, int fixed) {
    float min = 0, max = 0, pct = 0, auto_max = 0, fixed_sum = 0;
    int autos = 0;
    for (int i = 0; i < n; i++) {
        if (v[i].pct > 0) {
            v[i].pct = K_MIN(v[i].pct, 1 - K_MIN(pct, 1));
            pct += v[i].pct;
            v[i].w = K_MAX(v[i].min, v[i].pct * room);
            v[i].max = v[i].w;
        } else if (fixed) {
            v[i].w = v[i].fixed;
            v[i].min = v[i].max = v[i].w;
        }
        min += v[i].min;
        max += v[i].max;
        if (v[i].pct <= 0 && v[i].fixed <= 0) autos++, auto_max += v[i].max;
        if (v[i].fixed > 0) fixed_sum += v[i].max;
    }
    if (room < max && !fixed) { /* between the narrowest and the widest */
        float k = max > min ? K_CLAMP((room - min) / (max - min), 0, 1) : 0;
        for (int i = 0; i < n; i++) v[i].w = v[i].min + (v[i].max - v[i].min) * k;
        return;
    }
    float extra = room - max;
    for (int i = 0; i < n; i++) {
        v[i].w = v[i].max;
        if (extra <= 0) continue;
        if (autos) v[i].w += v[i].pct > 0 || v[i].fixed > 0 ? 0 : auto_max > 0 ? extra * v[i].max / auto_max : extra / (float)autos;
        else if (fixed_sum > 0) v[i].w += v[i].fixed > 0 ? extra * v[i].max / fixed_sum : 0;
        else v[i].w += max > 0 ? extra * v[i].max / max : extra / (float)n;
    }
}

void web_table_intrinsic(Layout *L, Box *b, float *min, float *max) {
    make_grid(L, b);
    web_resolve_edges(b, 0);
    Table *t = b->table;
    Col *v = k_alloc((size_t)(t->cols + 1) * sizeof(*v));
    measure_columns(L, b, v, 0);
    float pct_max = 0, pct = 0, rest = 0;
    *min = *max = spacing(b, 0) * (float)(t->cols + 1);
    for (int i = 0; i < t->cols; i++) {
        *min += v[i].min;
        *max += v[i].max;
        if (v[i].pct > 0) pct_max = K_MAX(pct_max, v[i].max / v[i].pct), pct += v[i].pct;
        else rest += v[i].max;
    }
    if (pct > 0 && pct < 0.99f) pct_max = K_MAX(pct_max, rest / (1 - pct));
    *max = K_MAX(*max, K_MIN(pct_max, 1e5f));
    for (Box *c = t->captions; c; c = c->next) {
        web_intrinsic(L, c);
        *min = K_MAX(*min, c->min_w);
        *max = K_MAX(*max, *min);
    }
    k_free(v);
}

/* ---- rows --------------------------------------------------------------------------------- */

static int valign(const Box *c) {
    int kw = c->style->vertical_align.kw;
    return kw == VA_TOP || kw == VA_MIDDLE || kw == VA_BOTTOM ? kw : VA_BASELINE;
}

/* Lays the cells of a row out at y; returns the height the row needs. */
static float lay_row(Layout *L, Box *b, int r, float y, float fy) {
    Table *t = b->table;
    float need = 0, base = 0, under = 0;
    for (Box *c = t->row_box[r]->first; c; c = c->next) {
        if (!c->cell || c->cell->row != r || c->cell->col >= t->cols) continue;
        const Cell *k = c->cell;
        Place p = web_place();
        p.force_w = t->col_x[k->col + k->colspan - 1] + t->col_w[k->col + k->colspan - 1] - t->col_x[k->col];
        p.fy = fy < 0 ? -1 : fy + y;
        web_layout_box(L, c, p.force_w, &p);
        k = c->cell;
        c->cell->base = web_box_baseline(c, 0);
        if (c->cell->base < 0) c->cell->base = c->h;
        if (k->rowspan != 1) continue;
        need = K_MAX(need, c->h);
        if (valign(c) == VA_BASELINE) {
            base = K_MAX(base, k->base);
            under = K_MAX(under, c->h - k->base);
        }
    }
    const Style *s = t->row_box[r]->style;
    need = K_MAX(need, base + under);
    if (css_is_len(s->height) && !css_has_pct(s->height)) need = K_MAX(need, s->height.v);
    if (css_is_len(s->min_height) && !css_has_pct(s->min_height)) need = K_MAX(need, s->min_height.v);
    return need;
}

static int row_pushed(const Box *row, float *push) {
    *push = 0;
    for (const Box *c = row->first; c; c = c->next) *push = K_MAX(*push, c->push);
    return *push > 0;
}

float web_layout_table(Layout *L, Box *b, float cb_w, const Place *p, float fy) {
    make_grid(L, b);
    web_resolve_edges(b, cb_w);
    Table *t = b->table;
    const Style *s = b->style;
    float gx = spacing(b, 0), gy = spacing(b, 1), ex = web_edges(b, 0);
    float w = p->force_w >= 0 ? p->force_w : web_definite(b, s->width, cb_w, 0);
    int fixed = s->table_fixed && w >= 0;
    Col *v = k_alloc((size_t)(t->cols + 1) * sizeof(*v));
    if (w < 0) {
        web_intrinsic(L, b);
        web_resolve_edges(b, cb_w);
        w = K_MAX(b->min_w, K_MIN(b->max_w, cb_w - K_MAX(b->margin[1] + b->margin[3], 0)));
    }
    if (p->force_w < 0) w = web_clamp_size(b, w, cb_w, p->cb_h, 0);
    measure_columns(L, b, v, fixed);
    float gaps = gx * (float)(t->cols + 1), min = 0;
    for (int i = 0; i < t->cols; i++) min += fixed ? v[i].fixed : v[i].min;
    w = K_MAX(w, min + gaps + ex);
    share_out(v, t->cols, w - ex - gaps, fixed);
    float x = web_inner_x(b) + gx, sum = 0;
    for (int i = 0; i < t->cols; i++) {
        t->col_x[i] = x;
        t->col_w[i] = v[i].w;
        x += v[i].w + gx;
        sum += v[i].w;
    }
    if (t->cols) w = K_MAX(w, sum + gaps + ex);
    k_free(v);
    if (s->direction == DIR_RTL)
        for (int i = 0; i < t->cols; i++) t->col_x[i] = w - t->col_x[i] - t->col_w[i];
    b->w = w;
    t->nheads = 0;

    float top = 0;
    int under = s->caption_bottom;
    for (int pass = 0; pass < 1 && !under; pass++)
        for (Box *c = t->captions; c; c = c->next) {
            Place q = web_place();
            q.fy = fy < 0 ? -1 : fy + top;
            q.force_w = -1;
            web_resolve_edges(c, w);
            web_layout_box(L, c, w, &q);
            c->x = c->margin[3];
            c->y = top + c->margin[0];
            top += c->h + c->margin[0] + c->margin[2];
        }
    t->grid_x = 0;
    t->grid_y = top;
    t->grid_w = w;

    float y = top + b->border[0] + b->pad[0] + gy, inner = y;
    float *row_y = k_alloc((size_t)(t->rows + 1) * sizeof(float)), *row_h = k_alloc((size_t)(t->rows + 1) * sizeof(float));
    int paged = L->page_h > 0 && fy >= 0;
    t->header_h = 0;
    int first_tall = 0; /* most tables have no cells of several rows: do not look for them at every row */
    while (first_tall < t->ncells && t->cells[first_tall]->cell->rowspan < 2) first_tall++;
    for (int r = 0; r < t->rows; r++) {
        Box *row = t->row_box[r];
        float h = lay_row(L, b, r, y, fy), push;
        if (paged) {
            float at = fy + y, shift = 0;
            int whole = row->style->break_inside == BRK_AVOID || r < t->header_rows;
            if ((row->style->break_before >= BRK_ALWAYS || (r && t->row_box[r - 1]->style->break_after >= BRK_ALWAYS)) && r)
                shift = web_page_left(L, at);
            else if (row_pushed(row, &push)) shift = push;
            else if (whole) shift = web_avoid_break(L, at, h);
            if (shift > 0) {
                if (r <= t->header_rows && t->header_rows) shift = K_MAX(shift, 0);
                float page_y = y + web_page_left(L, at) + (L->notes_ok && web_page_of(L, at) < L->d->nreserve ? L->d->reserve[web_page_of(L, at)] : 0);
                y = page_y;
                if (r > t->header_rows && t->header_rows && t->header_h < L->page_h / 2) {
                    K_PUSH(t->heads, t->nheads, t->cheads, y);
                    y += t->header_h;
                }
                h = lay_row(L, b, r, y, fy);
            }
        }
        row_y[r] = y;
        row_h[r] = h;
        /* cells that end here and started above may need more */
        for (int i = first_tall; i < t->ncells; i++) {
            const Cell *k = t->cells[i]->cell;
            if (k->row > r) break;
            if (k->rowspan < 2 || k->row + k->rowspan - 1 != r) continue;
            float have = row_y[r] + row_h[r] - row_y[k->row];
            if (t->cells[i]->h > have) row_h[r] += t->cells[i]->h - have;
        }
        y += row_h[r] + gy;
        if (r + 1 == t->header_rows) t->header_h = y - inner;
    }
    if (!t->rows) y -= gy;

    /* a height for the whole table goes to its rows */
    float h = p->force_h >= 0 ? p->force_h : web_definite(b, s->height, p->cb_h, 1);
    if (h >= 0 && !paged && t->rows) {
        float extra = h + top - (y + b->pad[2] + b->border[2]), all = 0;
        for (int r = 0; r < t->rows; r++) all += row_h[r];
        for (int r = 0; r < t->rows && extra > 0; r++) {
            float before = 0;
            for (int k = 0; k < r; k++) before += all > 0 ? extra * row_h[k] / all : extra / (float)t->rows;
            row_y[r] += before;
            if (r > 1000) break;
        }
        if (extra > 0) {
            for (int r = 0; r < t->rows; r++) row_h[r] += all > 0 ? extra * row_h[r] / all : extra / (float)t->rows;
            y += extra;
        }
    }

    /* everything in its place */
    float left = t->cols ? K_MIN(t->col_x[0], t->col_x[t->cols - 1]) : 0;
    float width = t->cols ? K_MAX(t->col_x[0] + t->col_w[0], t->col_x[t->cols - 1] + t->col_w[t->cols - 1]) - left : 0;
    for (Box *g = b->first; g; g = g->next) {
        g->x = left;
        g->w = width;
        g->y = inner;
        g->h = -1; /* no rows seen */
    }
    for (int r = 0; r < t->rows; r++) { /* the rows of a group are together */
        Box *g = t->row_box[r]->parent;
        if (g->h < 0) g->y = row_y[r];
        g->h = row_y[r] + row_h[r] - g->y;
    }
    for (Box *g = b->first; g; g = g->next) g->h = K_MAX(g->h, 0);
    for (int r = 0; r < t->rows; r++) {
        Box *row = t->row_box[r];
        float base = 0;
        row->x = 0;
        row->y = row_y[r] - row->parent->y;
        row->w = width;
        row->h = row_h[r];
        for (Box *c = row->first; c; c = c->next)
            if (c->cell && valign(c) == VA_BASELINE && c->cell->row == r) base = K_MAX(base, c->cell->base);
        for (Box *c = row->first; c; c = c->next) {
            if (!c->cell || c->cell->col >= t->cols) continue;
            const Cell *k = c->cell;
            int last = r + k->rowspan - 1;
            float full = row_y[last] + row_h[last] - row_y[r], had = c->h, dy = 0;
            switch (valign(c)) {
            case VA_MIDDLE: dy = (full - had) / 2; break;
            case VA_BOTTOM: dy = full - had; break;
            case VA_BASELINE: if (k->rowspan == 1) dy = K_MIN(base - k->base, full - had); break;
            }
            c->x = t->col_x[k->col] - left;
            if (s->direction == DIR_RTL) c->x = t->col_x[k->col + k->colspan - 1] - left;
            c->y = 0;
            c->h = K_MAX(full, 0);
            if (dy > 0.01f) web_shift_content(c, dy);
            float dx, ry;
            web_relative_offset(c, width, -1, &dx, &ry);
            c->x += dx;
            c->y += ry;
        }
        web_layout_abs(L, row);
    }
    for (Box *g = b->first; g; g = g->next) web_layout_abs(L, g);
    k_free(row_y);
    k_free(row_h);
    y += b->pad[2] + b->border[2];
    if (h >= 0) y = K_MAX(y, h + top);
    t->grid_h = y - top;
    for (Box *c = t->captions; c && under; c = c->next) {
        Place q = web_place();
        q.fy = fy < 0 ? -1 : fy + y;
        web_layout_box(L, c, w, &q);
        c->x = c->margin[3];
        c->y = y + c->margin[0];
        y += c->h + c->margin[0] + c->margin[2];
    }
    return y;
}
