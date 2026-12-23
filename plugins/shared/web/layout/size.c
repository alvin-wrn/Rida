/* Used values of widths, heights, margins, borders and padding. */
#include "web/layout/math.h"

#define HUGE_SIZE 1e7f

Place web_place(void) {
    Place p;
    memset(&p, 0, sizeof(p));
    p.fy = p.cb_h = p.force_w = p.force_h = -1;
    return p;
}

/* Sizes come from the author: keep them within what a float handles well. */
static float sane(float v) { return v > -HUGE_SIZE && v < HUGE_SIZE ? v : 0; }

void web_resolve_edges(Box *b, float cb_w) {
    const Style *s = b->style;
    int cell_like = b->type == BOX_ROW || b->type == BOX_ROW_GROUP;
    for (int i = 0; i < 4; i++) {
        b->margin[i] = cell_like || b->type == BOX_CELL ? 0 : sane(css_px(s->margin[i], cb_w));
        b->pad[i] = cell_like ? 0 : K_MAX(0, sane(css_px(s->padding[i], cb_w)));
        b->border[i] = cell_like ? 0 : K_MAX(0, sane(s->border_width[i].v));
    }
    if (s->border_collapse && b->cell)
        for (int i = 0; i < 4; i++) b->border[i] = b->cell->edge[i].w / 2;
    if (s->border_collapse && b->type == BOX_TABLE)
        for (int i = 0; i < 4; i++) b->pad[i] = 0, b->border[i] = b->table->edge[i];
}

float web_inner_x(const Box *b) { return b->border[3] + b->pad[3]; }
float web_inner_y(const Box *b) { return b->border[0] + b->pad[0]; }

float web_edges(const Box *b, int axis) {
    return axis ? b->border[0] + b->border[2] + b->pad[0] + b->pad[2] : b->border[1] + b->border[3] + b->pad[1] + b->pad[3];
}

float web_definite(const Box *b, CssLen l, float basis, int axis) {
    if (!css_is_len(l) || (basis < 0 && css_has_pct(l))) return -1;
    float v = K_MAX(0, sane(css_px(l, K_MAX(basis, 0)))), e = web_edges(b, axis);
    return b->style->box_sizing == BOX_BORDER || b->type == BOX_TABLE ? K_MAX(v, e) : v + e;
}

float web_clamp_size(const Box *b, float v, float cb_w, float cb_h, int axis) {
    const Style *s = b->style;
    float basis = axis ? cb_h : cb_w;
    float hi = web_definite(b, axis ? s->max_height : s->max_width, basis, axis);
    float lo = web_definite(b, axis ? s->min_height : s->min_width, basis, axis);
    if (hi >= 0 && v > hi) v = hi;
    if (lo >= 0 && v < lo) v = lo;
    return K_CLAMP(v, 0, HUGE_SIZE);
}

float web_replaced_size(const Box *b, float cb_w, float cb_h, float *out_h) {
    const Style *s = b->style;
    Replaced *r = b->repl;
    float ex = web_edges(b, 0), ey = web_edges(b, 1), ratio = s->aspect > 0 ? s->aspect : r->ratio;
    float w = web_definite(b, s->width, cb_w, 0), h = web_definite(b, s->height, cb_h, 1);
    int auto_w = w < 0, auto_h = h < 0;
    if (!auto_w) w -= ex;
    if (!auto_h) h -= ey;
    if (auto_w && auto_h) {
        w = r->w;
        h = r->h;
        if (w <= 0 && h > 0 && ratio > 0) w = h * ratio;
        if (w <= 0) w = ratio > 0 ? K_MAX(cb_w - ex - b->margin[1] - b->margin[3], 0) : 300;
        if (h <= 0) h = ratio > 0 ? w / ratio : 150;
    } else if (auto_h) {
        h = ratio > 0 ? w / ratio : r->h > 0 ? r->h : 150;
    } else if (auto_w) {
        w = ratio > 0 ? h * ratio : r->w > 0 ? r->w : 300;
    }
    /* limits on one side carry over to the other while that one is automatic */
    float lim = K_MAX(web_clamp_size(b, w + ex, cb_w, cb_h, 0) - ex, 0);
    if (lim != w) {
        if (auto_h && ratio > 0) h = lim / ratio;
        w = lim;
    }
    lim = K_MAX(web_clamp_size(b, h + ey, cb_w, cb_h, 1) - ey, 0);
    if (lim != h) {
        if (auto_w && ratio > 0) w = K_MAX(web_clamp_size(b, lim * ratio + ex, cb_w, cb_h, 0) - ex, 0);
        h = lim;
    }
    /* a picture taller than the screen could never be seen whole: both sides
     * shrink together, so that nothing gets distorted */
    r->centred = 0;
    if (r->cap > 0 && h + ey > r->cap && h > 0) {
        r->centred = w + ex > cb_w * 0.9f;
        lim = K_MAX(r->cap - ey, 1);
        w *= lim / h;
        h = lim;
    }
    *out_h = K_MIN(h + ey, HUGE_SIZE);
    return K_MIN(w + ex, HUGE_SIZE);
}

void web_relative_offset(const Box *b, float cb_w, float cb_h, float *dx, float *dy) {
    const Style *s = b->style;
    *dx = *dy = 0;
    if (s->position != POS_RELATIVE) return;
    if (css_is_len(s->inset[3])) *dx = sane(css_px(s->inset[3], cb_w));
    else if (css_is_len(s->inset[1])) *dx = -sane(css_px(s->inset[1], cb_w));
    if (css_is_len(s->inset[0]) && !(cb_h < 0 && css_has_pct(s->inset[0]))) *dy = sane(css_px(s->inset[0], K_MAX(cb_h, 0)));
    else if (css_is_len(s->inset[2]) && !(cb_h < 0 && css_has_pct(s->inset[2]))) *dy = -sane(css_px(s->inset[2], K_MAX(cb_h, 0)));
}

/* ---- intrinsic widths ------------------------------------------------------------ */

static void flow_intrinsic(Layout *L, Box *b, float *min, float *max) {
    float floats = 0;
    *min = *max = 0;
    if (b->lines) {
        web_lines_intrinsic(L, b, min, max);
        return;
    }
    for (Box *c = b->first; c; c = c->next) {
        if (c->abs) continue;
        web_intrinsic(L, c);
        float m = K_MAX(c->margin[1] + c->margin[3], -c->min_w);
        *min = K_MAX(*min, c->min_w + m);
        if (c->flt) {
            floats += c->max_w + m;
        } else {
            floats = 0;
            *max = K_MAX(*max, c->max_w + m);
        }
        *max = K_MAX(*max, floats);
    }
}

void web_intrinsic(Layout *L, Box *b) {
    if (b->intrinsic_ok) return;
    const Style *s = b->style;
    float min = 0, max = 0;
    b->intrinsic_ok = 1;
    b->settled = 0;
    web_resolve_edges(b, 0);
    if (++L->depth > WEB_MAX_NESTING) {
        L->depth--;
        return;
    }
    if (b->type == BOX_REPLACED) {
        float h;
        max = web_replaced_size(b, 0, -1, &h);
        if (css_has_pct(s->width) || (css_is_len(s->max_width) && css_has_pct(s->max_width))) {
            /* a percentage of a width not known yet: could be nothing at all */
            Style t = *s;
            Box probe = *b;
            probe.style = &t;
            t.max_width.kind = L_NONE;
            if (css_has_pct(s->width)) t.width.kind = L_AUTO;
            max = web_replaced_size(&probe, 0, -1, &h);
            min = web_edges(b, 0);
        } else {
            min = max;
        }
        b->min_w = min;
        b->max_w = max;
        L->depth--;
        return;
    }
    float fixed = web_definite(b, s->width, -1, 0);
    if (fixed >= 0 && b->type != BOX_TABLE) {
        min = max = fixed;
    } else if (s->container_type && b->type != BOX_TABLE) { /* its contents depend on it, not the other way round */
        min = max = web_edges(b, 0);
    } else {
        switch (b->type) {
        case BOX_TABLE: web_table_intrinsic(L, b, &min, &max); break;
        case BOX_FLEX: web_flex_intrinsic(L, b, &min, &max); break;
        case BOX_GRID: web_grid_intrinsic(L, b, &min, &max); break;
        case BOX_TURN: { /* the lines in it make its width: they have to be laid out */
            Place p = web_place();
            web_layout_turn(L, b, 1e5f, &p);
            b->settled = 0;
            min = max = b->w;
            if (!(b->turn & 1)) web_intrinsic(L, b->first), min = b->first->min_w, max = b->first->max_w;
            break;
        }
        case BOX_MATH:
            web_layout_math(L, b);
            min = max = b->w;
            break;
        case BOX_RUBY:
            for (Box *c = b->first; c; c = c->next) {
                web_intrinsic(L, c);
                min = K_MAX(min, c->max_w);
            }
            max = min;
            break;
        default: flow_intrinsic(L, b, &min, &max);
        }
        if (b->slices && s->column_count > 1 && css_is_len(s->column_width)) max = K_MAX(max, s->column_width.v * (float)s->column_count);
        min += web_edges(b, 0);
        max += web_edges(b, 0);
        if (fixed >= 0) min = max = K_MAX(min, fixed);
        if (s->width.kind == L_MIN_CONTENT) max = min;
        if (s->width.kind == L_MAX_CONTENT) min = max;
    }
    b->min_w = web_clamp_size(b, min, -1, -1, 0);
    b->max_w = K_MAX(web_clamp_size(b, max, -1, -1, 0), b->min_w);
    L->depth--;
}

/* ---- baselines ----------------------------------------------------------------------- */

float web_box_baseline(const Box *b, int last) {
    if (b->type == BOX_REPLACED || b->type == BOX_TURN) return -1;
    if (b->type == BOX_MATH) return K_MAX(b->math->asc, 0);
    if (b->lines) {
        const Inline *in = b->inl;
        if (!in || !in->nlines) return -1;
        return in->lines[last ? in->nlines - 1 : 0].baseline;
    }
    if (b->type == BOX_ROW) {
        float best = -1;
        for (const Box *c = b->first; c; c = c->next) {
            float v = web_box_baseline(c, 0);
            if (v >= 0) best = K_MAX(best, c->y + v);
        }
        return best;
    }
    if (b->type == BOX_TABLE) last = 0;
    for (const Box *c = last ? b->last : b->first; c; c = last ? c->prev : c->next) {
        if (!web_in_flow(c)) continue;
        float v = web_box_baseline(c, last);
        if (v >= 0) return c->y + v;
    }
    return -1;
}

/* Moves everything inside a box down. */
void web_shift_content(Box *b, float dy) {
    if (dy == 0) return;
    b->settled = 0;
    if (b->lines && b->inl) {
        for (int i = 0; i < b->inl->nlines; i++) b->inl->lines[i].y += dy, b->inl->lines[i].baseline += dy;
        for (int i = 0; i < b->inl->nfrags; i++) {
            Frag *f = &b->inl->frags[i];
            f->y += dy;
            if (f->type == FRAG_OBJECT) f->box->y += dy;
        }
        for (int i = 0; i < b->inl->natoms; i++) {
            Atom *a = &b->inl->atoms[i];
            if (a->type == ATOM_FLOAT) a->box->y += dy;
            if (a->type == ATOM_ABS) a->box->static_y += dy;
        }
        return;
    }
    for (Box *c = b->first; c; c = c->next) {
        if (c->abs) c->static_y += dy;
        else c->y += dy;
    }
    if (b->marker_box) b->marker_box->y += dy;
}
