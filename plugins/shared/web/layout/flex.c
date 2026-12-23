/* Flexible boxes (CSS Flexible Box Layout 1, section 9). */
#include "web/layout/box.h"

typedef struct Item {
    Box *b;
    float base, hypo, main, cross; /* border box sizes */
    float min, max;
    float edge_main, edge_cross;   /* margins of both sides */
    float pos_main, pos_cross;
    int frozen, order;
} Item;

/* Side of a box: axis 0 = left/right, 1 = top/bottom; end 0 or 1. */
static int side(int axis, int end) { return axis ? (end ? 2 : 0) : (end ? 1 : 3); }
static float margins(const Box *b, int axis) { return b->margin[side(axis, 0)] + b->margin[side(axis, 1)]; }
static int auto_margin(const Box *b, int axis, int end) { return b->style->margin[side(axis, end)].kind == L_AUTO; }

static int collect(Box *b, Item **out) {
    int n = 0, cap = 0;
    Item *v = NULL;
    for (Box *c = b->first; c; c = c->next) {
        if (c->abs) {
            c->static_x = web_inner_x(b);
            c->static_y = web_inner_y(b);
            continue;
        }
        Item it;
        memset(&it, 0, sizeof(it));
        it.b = c;
        it.order = c->style->order;
        K_PUSH(v, n, cap, it);
    }
    for (int i = 1; i < n; i++) { /* stable, and nearly always sorted already */
        Item t = v[i];
        int k = i;
        for (; k && v[k - 1].order > t.order; k--) v[k] = v[k - 1];
        v[k] = t;
    }
    *out = v;
    return n;
}

void web_flex_intrinsic(Layout *L, Box *b, float *min, float *max) {
    Item *v;
    int n = collect(b, &v), row = b->style->flex_direction <= FD_ROW_REVERSE;
    float gap = K_MAX(css_px(b->style->gap[1], 0), 0);
    *min = *max = 0;
    for (int i = 0; i < n; i++) {
        web_intrinsic(L, v[i].b);
        float m = margins(v[i].b, 0), lo = v[i].b->min_w + m, hi = v[i].b->max_w + m;
        if (row) {
            *max += hi + (i ? gap : 0);
            if (b->style->flex_wrap) *min = K_MAX(*min, lo);
            else *min += lo + (i ? gap : 0);
        } else {
            *min = K_MAX(*min, lo);
            *max = K_MAX(*max, hi);
        }
    }
    k_free(v);
}

static float lay(Layout *L, Item *it, float w, float h, float cb_w, float cb_h) {
    Place p = web_place();
    p.force_w = w;
    p.force_h = h;
    p.cb_h = cb_h;
    p.shrink = 1;
    web_layout_box(L, it->b, cb_w, &p);
    return it->b->h;
}

static void resolve(Item *v, int n, float room, float gap) {
    float used = gap * (float)(n - 1);
    for (int i = 0; i < n; i++) used += v[i].hypo + v[i].edge_main;
    int grow = used < room;
    for (int i = 0; i < n; i++) {
        float f = grow ? v[i].b->style->flex_grow : v[i].b->style->flex_shrink;
        v[i].main = v[i].hypo;
        v[i].frozen = f == 0 || (grow ? v[i].base > v[i].hypo : v[i].base < v[i].hypo);
    }
    for (int pass = 0; pass <= n; pass++) {
        float free = room - gap * (float)(n - 1), sum = 0, scaled = 0, violation = 0;
        int left = 0;
        for (int i = 0; i < n; i++) {
            free -= v[i].edge_main + (v[i].frozen ? v[i].main : v[i].base);
            if (v[i].frozen) continue;
            left++;
            sum += grow ? v[i].b->style->flex_grow : v[i].b->style->flex_shrink;
            scaled += v[i].b->style->flex_shrink * v[i].base;
        }
        if (!left) return;
        if (sum < 1) free *= sum;
        for (int i = 0; i < n; i++) {
            if (v[i].frozen) continue;
            float t = v[i].base;
            if (grow) t += free * v[i].b->style->flex_grow / sum;
            else if (scaled > 0) t += free * v[i].b->style->flex_shrink * v[i].base / scaled;
            v[i].main = K_MAX(K_CLAMP(t, v[i].min, K_MAX(v[i].max, v[i].min)), 0);
            violation += v[i].main - t;
        }
        for (int i = 0; i < n; i++) {
            if (v[i].frozen) continue;
            float f = v[i].main;
            if (violation == 0 || (violation > 0 ? f <= v[i].min : f >= v[i].max)) v[i].frozen = 1;
        }
    }
}

/* Offset of the first item and the room added between items. */
static void distribute(int how, float free, int n, float *start, float *between) {
    *start = *between = 0;
    switch (how) {
    case AL_END: case AL_RIGHT: *start = free; break;
    case AL_CENTER: *start = free / 2; break;
    case AL_BETWEEN: if (free > 0 && n > 1) *between = free / (float)(n - 1); break;
    case AL_AROUND: if (free > 0) *between = free / (float)n, *start = *between / 2; break;
    case AL_EVENLY: if (free > 0) *between = free / (float)(n + 1), *start = *between; break;
    }
}

float web_layout_flex(Layout *L, Box *b, float w, float h, float fy) {
    const Style *s = b->style;
    int col = s->flex_direction >= FD_COLUMN, reverse = s->flex_direction & 1, wrap = s->flex_wrap != FW_NOWRAP;
    float gap = K_MAX(css_px(s->gap[col ? 0 : 1], w), 0), line_gap = K_MAX(css_px(s->gap[col ? 1 : 0], w), 0);
    float room = col ? h : w; /* < 0: as long as the content */
    Item *v;
    int n = collect(b, &v);
    (void)fy;
    for (int i = 0; i < n; i++) {
        Item *it = &v[i];
        Box *c = it->b;
        const Style *cs = c->style;
        web_intrinsic(L, c);
        web_resolve_edges(c, w);
        it->edge_main = margins(c, col);
        it->edge_cross = margins(c, !col);
        float basis = -1, natural;
        if (css_is_len(cs->flex_basis)) basis = web_definite(c, cs->flex_basis, room, col);
        if (basis < 0 && cs->flex_basis.kind == L_AUTO) basis = web_definite(c, col ? cs->height : cs->width, room, col);
        if (col) {
            int stretch = (cs->align_self == AL_AUTO ? s->align_items : cs->align_self) <= AL_STRETCH && cs->width.kind == L_AUTO;
            float force = stretch && c->type != BOX_REPLACED && !wrap ? K_MAX(web_clamp_size(c, w - it->edge_cross, w, h, 0), 0) : -1;
            natural = basis >= 0 && css_is_len(cs->min_height) ? 0 : lay(L, it, force, -1, w, h);
        } else {
            natural = c->max_w;
            if (c->type == BOX_REPLACED) {
                float rh;
                natural = web_replaced_size(c, w, h, &rh);
            }
        }
        it->base = basis >= 0 ? basis : natural;
        it->max = web_definite(c, col ? cs->max_height : cs->max_width, room, col);
        if (it->max < 0) it->max = 1e7f;
        it->min = web_definite(c, col ? cs->min_height : cs->min_width, room, col);
        if (it->min < 0) { /* automatic minimum: the content, unless it scrolls */
            float content = col ? natural : c->min_w, given = web_definite(c, col ? cs->height : cs->width, room, col);
            it->min = cs->overflow_x != OVER_VISIBLE ? web_edges(c, col) : given >= 0 ? K_MIN(given, content) : content;
            it->min = K_MIN(it->min, it->max);
        }
        it->hypo = K_MAX(K_CLAMP(it->base, it->min, K_MAX(it->max, it->min)), 0);
    }

    /* lines */
    float cross_total = 0, longest = 0;
    int nlines = 0;
    int *line_end = k_alloc((size_t)(n + 1) * sizeof(int));
    float *line_cross = k_alloc((size_t)(n + 1) * sizeof(float)), *line_base = k_alloc((size_t)(n + 1) * sizeof(float));
    for (int i = 0; i < n;) {
        float used = 0;
        int e = i;
        while (e < n) {
            float add = v[e].hypo + v[e].edge_main + (e > i ? gap : 0);
            if (wrap && room >= 0 && e > i && used + add > room + 0.01f) break;
            used += add;
            e++;
        }
        resolve(v + i, e - i, room >= 0 ? room : used, gap);
        float cross = 0, above = 0, below = 0, along = gap * (float)(e - i - 1);
        for (int k = i; k < e; k++) {
            Item *it = &v[k];
            Box *c = it->b;
            along += it->main + it->edge_main;
            if (col) {
                int stretch = (c->style->align_self == AL_AUTO ? s->align_items : c->style->align_self) <= AL_STRETCH;
                float force = stretch && c->style->width.kind == L_AUTO && c->type != BOX_REPLACED && !wrap
                                  ? K_MAX(web_clamp_size(c, w - it->edge_cross, w, h, 0), 0) : -1;
                lay(L, it, force, it->main, w, h);
                it->cross = c->w;
            } else {
                lay(L, it, it->main, -1, w, h);
                it->cross = c->h;
                int al = c->style->align_self == AL_AUTO ? s->align_items : c->style->align_self;
                if (al == AL_BASELINE) {
                    float base = web_box_baseline(c, 0);
                    if (base < 0) base = c->h;
                    above = K_MAX(above, base + c->margin[0]);
                    below = K_MAX(below, c->h - base + c->margin[2]);
                }
            }
            cross = K_MAX(cross, it->cross + it->edge_cross);
        }
        longest = K_MAX(longest, along);
        line_end[nlines] = e;
        line_base[nlines] = above;
        line_cross[nlines++] = K_MAX(cross, above + below);
        cross_total += K_MAX(cross, above + below) + (i ? line_gap : 0);
        i = e;
    }
    float cross_room = col ? w : h;
    if (nlines == 1 && !wrap && cross_room >= 0) line_cross[0] = cross_total = cross_room;
    float free = cross_room >= 0 ? cross_room - cross_total : 0, at, between;
    if ((s->align_content == AL_NORMAL || s->align_content == AL_STRETCH) && free > 0 && nlines)
        for (int i = 0; i < nlines; i++) line_cross[i] += free / (float)nlines;
    distribute(s->align_content, free, K_MAX(nlines, 1), &at, &between);

    float main_size = room >= 0 ? room : longest, x0 = web_inner_x(b), y0 = web_inner_y(b);
    float all_cross = cross_room >= 0 ? cross_room : cross_total;
    int flip_main = reverse ^ (!col && s->direction == DIR_RTL), flip_cross = s->flex_wrap == FW_WRAP_REVERSE;
    for (int l = 0, i = 0; l < nlines; l++) {
        int e = line_end[l], autos = 0;
        float left = main_size - gap * (float)(e - i - 1), pos, sp;
        for (int k = i; k < e; k++) {
            left -= v[k].main + v[k].edge_main;
            autos += auto_margin(v[k].b, col, 0) + auto_margin(v[k].b, col, 1);
        }
        distribute(s->justify_content, autos && left > 0 ? 0 : left, e - i, &pos, &sp);
        if ((s->justify_content == AL_LEFT || s->justify_content == AL_RIGHT) && flip_main) pos = left - pos;
        float each = autos && left > 0 ? left / (float)autos : 0;
        for (int k = i; k < e; k++) {
            Item *it = &v[k];
            Box *c = it->b;
            int al = c->style->align_self == AL_AUTO ? s->align_items : c->style->align_self;
            if (auto_margin(c, col, 0)) pos += each;
            float mpos = pos + c->margin[side(col, flip_main && !col ? 1 : 0)];
            pos += it->main + it->edge_main + gap + sp;
            if (auto_margin(c, col, 1)) pos += each;
            float slack = line_cross[l] - it->cross - it->edge_cross, off = 0;
            int a0 = auto_margin(c, !col, 0), a1 = auto_margin(c, !col, 1);
            int is_auto = (col ? c->style->width.kind : c->style->height.kind) == L_AUTO;
            if ((a0 || a1) && slack > 0) {
                off = a0 && a1 ? slack / 2 : a0 ? slack : 0;
            } else if (al <= AL_STRETCH) {
                if (is_auto && c->type != BOX_REPLACED && slack != 0) {
                    float size = web_clamp_size(c, line_cross[l] - it->edge_cross, w, h, !col);
                    if (col) lay(L, it, size, it->main, w, h);
                    else lay(L, it, it->main, size, w, h);
                    it->cross = size;
                }
            } else if (al == AL_END) {
                off = slack;
            } else if (al == AL_CENTER) {
                off = slack / 2;
            } else if (al == AL_BASELINE && !col) {
                float base = web_box_baseline(c, 0);
                off = line_base[l] - (base < 0 ? c->h : base) - c->margin[0];
            }
            if (flip_cross && al != AL_BASELINE) off = K_MAX(slack, 0) - off;
            float cpos = at + off + c->margin[side(!col, 0)];
            if (flip_main) mpos = main_size - mpos - it->main;
            if (flip_cross) cpos = all_cross - at - line_cross[l] + off + c->margin[side(!col, 0)];
            float dx, dy;
            web_relative_offset(c, w, h, &dx, &dy);
            c->x = x0 + (col ? cpos : mpos) + dx;
            c->y = y0 + (col ? mpos : cpos) + dy;
        }
        at += line_cross[l] + line_gap + between;
        i = e;
    }
    k_free(v);
    k_free(line_end);
    k_free(line_cross);
    k_free(line_base);
    return col ? main_size : all_cross;
}
