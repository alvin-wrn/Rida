/* Painting order (CSS 2.1, appendix E), clipping, columns, vertical pages. */
#include "web/layout/math.h"
#include "web/paint/paint.h"
#include "web/svg/svg.h"

#include <math.h>

/* ---- helpers --------------------------------------------------------------------- */

int web_is_straight(KMat m) { return m.b == 0 && m.c == 0; }
int web_painter_stop(const Painter *p) { return p->cancel && *p->cancel; }

static void transform_bounds(KMat m, const float r[4], float o[4]) {
    o[0] = o[1] = 1e9f;
    o[2] = o[3] = -1e9f;
    for (int i = 0; i < 4; i++) {
        KPt q = k_mat_apply(m, r[i & 1 ? 2 : 0], r[i & 2 ? 3 : 1]);
        o[0] = K_MIN(o[0], q.x);
        o[1] = K_MIN(o[1], q.y);
        o[2] = K_MAX(o[2], q.x);
        o[3] = K_MAX(o[3], q.y);
    }
}

void web_painter_update(Painter *p) {
    KRect k = p->c->clip;
    KMat inv;
    float r[4] = {(float)k.x0, (float)k.y0, (float)k.x1, (float)k.y1};
    if (k.x0 >= k.x1 || k.y0 >= k.y1 || !k_mat_invert(p->m, &inv)) {
        p->clip[0] = p->clip[1] = 1e9f;
        p->clip[2] = p->clip[3] = -1e9f;
        return;
    }
    transform_bounds(inv, r, p->clip);
}

static int snap(float v) { return (int)floorf(K_CLAMP(v, -1e8f, 1e8f) + 0.5f); }

KRect web_device_rect(const Painter *p, RectF r) {
    float in[4] = {r.x, r.y, r.x + r.w, r.y + r.h}, o[4];
    transform_bounds(p->m, in, o);
    KRect k = {snap(o[0]), snap(o[1]), snap(o[2]), snap(o[3])};
    return k;
}

static int quarter_turn(KMat m) { return m.a == 0 && m.d == 0; }

void web_fill(Painter *p, RectF r, const KPaint *paint) {
    if (r.w <= 0 || r.h <= 0) return;
    if (web_is_straight(p->m) || quarter_turn(p->m)) {
        KRect k = web_device_rect(p, r);
        if (k.x1 == k.x0) k.x1++; /* a hairline never disappears */
        if (k.y1 == k.y0) k.y1++;
        k_canvas_fill_rect(p->c, k, paint);
        return;
    }
    KPath path = {0};
    k_path_rect(&path, r.x, r.y, r.w, r.h);
    k_canvas_fill_path(p->c, &path, p->m, 0, paint);
    k_path_free(&path);
}

void web_stand_up(Painter *p, const Style *s, RectF r, const float *border, const float *pad, Upright *u) {
    u->s = s;
    u->r = r;
    u->border = border;
    u->pad = pad;
    u->was = p->m;
    if (!s->orient) return;
    if (s->upright) u->s = s->upright;
    u->r = (RectF){0, 0, r.h, r.w};
    web_upright_sides(s->orient, border, u->sides[0]);
    web_upright_sides(s->orient, pad, u->sides[1]);
    u->border = u->sides[0];
    u->pad = u->sides[1];
    p->m = k_mat_mul(k_mat_mul(web_upright_mat(s->orient, r.w, r.h), k_mat(1, 0, 0, 1, r.x, r.y)), p->m);
    web_painter_update(p);
}

void web_lay_down(Painter *p, const Upright *u) {
    if (!memcmp(&u->was, &p->m, sizeof(p->m))) return;
    p->m = u->was;
    web_painter_update(p);
}

static KMat transform_of(const Style *s, float w, float h);

KMat web_box_transform(const Box *b) {
    const Style *s = b->style;
    if (!s->orient || !s->upright) return transform_of(s, b->w, b->h);
    KMat up = web_upright_mat(s->orient, b->w, b->h), down;
    k_mat_invert(up, &down);
    return k_mat_mul(k_mat_mul(down, transform_of(s->upright, b->h, b->w)), up);
}

static KMat transform_of(const Style *s, float w, float h) {
    KMat m = k_mat_identity();
    const CssTransform *t = s->transform.v;
    for (int i = 0; i < s->transform.n; i++) {
        KMat step = t[i].op == 't' ? k_mat(1, 0, 0, 1, css_px(t[i].x, w), css_px(t[i].y, h))
                                   : k_mat(t[i].m[0], t[i].m[1], t[i].m[2], t[i].m[3], 0, 0);
        m = k_mat_mul(step, m);
    }
    float ox = css_px(s->transform_origin[0], w), oy = css_px(s->transform_origin[1], h);
    return k_mat_mul(k_mat_mul(k_mat(1, 0, 0, 1, -ox, -oy), m), k_mat(1, 0, 0, 1, ox, oy));
}

/* ---- one box ------------------------------------------------------------------------ */

enum { PHASE_BLOCKS, PHASE_FLOATS, PHASE_INLINE };

static void paint_group(Painter *p, const Box *b, float x, float y, int stacking);
static void group_contents(Painter *p, const Box *b, float x, float y);
static void paint_line(Painter *p, const Box *b, const Line *l, const Box *within, float x, float y);
static void paint_phase(Painter *p, const Box *b, float x, float y, int phase);

static int visible(const Painter *p, const Box *b, float x, float y) {
    return x + b->ink[0] < p->clip[2] && x + b->ink[2] > p->clip[0] && y + b->ink[1] < p->clip[3] && y + b->ink[3] > p->clip[1];
}

static void clip_to(Painter *p, const Style *s, RectF r, const float border[4], int rounded) {
    Upright u;
    web_stand_up(p, s, r, border, border, &u);
    r = u.r;
    border = u.border;
    RectF in = {r.x + border[3], r.y + border[0], r.w - border[1] - border[3], r.h - border[0] - border[2]};
    Corners c;
    memset(&c, 0, sizeof(c));
    if (rounded) c = web_inset_corners(web_corners(u.s, r.w, r.h), border);
    if (!c.any && web_is_straight(p->m)) {
        k_canvas_clip_rect(p->c, web_device_rect(p, in));
    } else {
        KPath path = {0};
        web_rounded(&path, in, &c);
        k_canvas_clip_path(p->c, &path, p->m, 0);
        k_path_free(&path);
    }
    p->m = u.was;
    web_painter_update(p);
}

static void paint_replaced(Painter *p, const Box *b, RectF laid) {
    Upright u;
    web_stand_up(p, b->style, laid, b->border, b->pad, &u);
    const Style *s = u.s;
    RectF r = u.r;
    float edge[4];
    for (int i = 0; i < 4; i++) edge[i] = u.border[i] + u.pad[i];
    RectF in = {r.x + edge[3], r.y + edge[0], r.w - edge[1] - edge[3], r.h - edge[0] - edge[2]};
    if (in.w <= 0 || in.h <= 0) {
        web_lay_down(p, &u);
        return;
    }
    KClipState save = k_canvas_save(p->c);
    int round = web_corners(s, r.w, r.h).any;
    if (round || s->object_fit == FIT_COVER || s->object_fit == FIT_NONE) clip_to(p, s, r, edge, round);
    if (b->repl->kind == REPL_SVG) {
        KMat m = k_mat_mul(k_mat(1, 0, 0, 1, in.x, in.y), p->m);
        KClipState inner = k_canvas_save(p->c);
        if (s->overflow_x != OVER_VISIBLE) clip_to(p, s, r, edge, 0);
        float vw = p->vw, vh = p->vh;
        p->vw = p->vh = 0;
        web_svg_paint(p, b->repl->svg, m, in.w, in.h);
        p->vw = vw;
        p->vh = vh;
        k_canvas_restore(p->c, inner);
    } else {
        if (b->repl->url) web_paint_image_fit(p, s, b->repl->url, in);
        if (b->repl->kind == REPL_PLACEHOLDER) {
            float size = K_MIN(K_MIN(in.w, in.h) * 0.4f, 64), cx = in.x + in.w / 2, cy = in.y + in.h / 2;
            KPath path = {0};
            k_path_ellipse(&path, cx, cy, size / 2, size / 2);
            KPaint disc = k_solid(0x80000000), arrow = k_solid(0xFFFFFFFF);
            k_canvas_fill_path(p->c, &path, p->m, 0, &disc);
            k_path_reset(&path);
            k_path_move(&path, cx - size * 0.13f, cy - size * 0.2f);
            k_path_line(&path, cx + size * 0.22f, cy);
            k_path_line(&path, cx - size * 0.13f, cy + size * 0.2f);
            k_path_close(&path);
            k_canvas_fill_path(p->c, &path, p->m, 0, &arrow);
            k_path_free(&path);
        }
    }
    k_canvas_restore(p->c, save);
    p->m = u.was;
    web_painter_update(p);
}

static void collapsed_borders(Painter *p, const Box *t, float x, float y) {
    for (int i = 0; i < t->table->ncells; i++) {
        const Box *c = t->table->cells[i], *row = c->parent, *g = row->parent;
        float cx = x + g->x + row->x + c->x, cy = y + g->y + row->y + c->y;
        if (cy - 20 > p->clip[3] || cy + c->h + 20 < p->clip[1]) continue;
        for (int side = 0; side < 4; side++) {
            const Edge *e = &c->cell->edge[side];
            if (e->w <= 0 || e->style <= BS_HIDDEN) continue;
            /* reach over the corners, half of each crossing border */
            float a = c->cell->edge[side & 1 ? 0 : 3].w / 2, z = c->cell->edge[side & 1 ? 2 : 1].w / 2;
            RectF r = side & 1 ? (RectF){cx + (side == 1 ? c->w : 0) - e->w / 2, cy - a, e->w, c->h + a + z}
                               : (RectF){cx - a, cy + (side == 2 ? c->h : 0) - e->w / 2, c->w + a + z, e->w};
            web_paint_edge(p, r, side, e->style, web_color(e->color, e->from));
        }
    }
}

static int cell_hidden(const Box *b) {
    return b->type == BOX_CELL && b->style->empty_cells_hide && !b->style->border_collapse && !b->has_content && !b->first;
}

static void background(Painter *p, const Style *s, RectF r, const float *border, const float *pad, int text) {
    if (!(s->background.v >> 24) && !s->background.current && !s->bg_image.n) return;
    Upright u;
    web_stand_up(p, s, r, border, pad, &u);
    web_paint_background(p, u.s, u.r, u.border, u.pad, text);
    web_lay_down(p, &u);
}

/* The background layers cut out by the text of a box; of an inline box, by what it has in a line of `b`. */
static void through_letters(Painter *p, const Box *b, const Line *l, const Box *part, RectF r, const float border[4], const float pad[4], float x, float y) {
    KClipState save = k_canvas_save(p->c);
    KRect k = web_device_rect(p, r);
    k_canvas_clip_rect(p->c, k);
    if (p->c->clip.x0 < p->c->clip.x1 && p->c->clip.y0 < p->c->clip.y1) {
        KCanvas letters = k_canvas_layer_begin(p->c), *old = p->c;
        p->c = &letters;
        p->ink_only = 1;
        web_painter_update(p);
        if (l) paint_line(p, b, l, part, x, y);
        else group_contents(p, b, x, y);
        p->ink_only = 0;
        p->c = old;
        k_canvas_clip_layer(p->c, &letters, 0);
        k_canvas_done(&letters);
        k_free(letters.px);
        web_painter_update(p);
        background(p, part->style, r, border, pad, 1);
    }
    k_canvas_restore(p->c, save);
    web_painter_update(p);
}

static void outline(Painter *p, const Style *s, RectF r) {
    static const float none[4] = {0, 0, 0, 0};
    if (s->outline_width.v <= 0 || p->ink_only) return;
    Upright u;
    web_stand_up(p, s, r, none, none, &u);
    web_paint_outline(p, u.s, u.r);
    web_lay_down(p, &u);
}

static void paint_decorations(Painter *p, const Box *b, float x, float y) {
    const Style *s = b->style;
    if (s->visibility != VIS_VISIBLE || b->type == BOX_RUBY || cell_hidden(b) || p->ink_only) return;
    RectF r = {x, y, b->w, b->h};
    if (b->type == BOX_TABLE) r.y += b->table->grid_y, r.h = b->table->grid_h; /* captions stay outside */
    if (b->type == BOX_CELL && b->cell) {
        /* the backgrounds of the row and its group show through each cell */
        static const float none[4] = {0, 0, 0, 0};
        const Box *row = b->parent;
        if (row && row->parent) {
            background(p, row->parent->style, r, none, none, 0);
            background(p, row->style, r, none, none, 0);
        }
        if (s->border_collapse) {
            background(p, s, r, none, none, 0);
            if (web_clips_to_text(s)) through_letters(p, b, NULL, b, r, none, none, x, y);
            return;
        }
    }
    if (b->type == BOX_ROW || b->type == BOX_ROW_GROUP) return;
    Upright u;
    web_stand_up(p, s, r, b->border, b->pad, &u);
    web_paint_shadows(p, u.s, u.r, u.border, 0);
    if (s != p->d->canvas_style) {
        web_paint_background(p, u.s, u.r, u.border, u.pad, 0);
        if (web_clips_to_text(s)) {
            web_lay_down(p, &u);
            through_letters(p, b, NULL, b, r, b->border, b->pad, x, y);
            web_stand_up(p, s, r, b->border, b->pad, &u);
        }
    }
    web_paint_shadows(p, u.s, u.r, u.border, 1);
    if (b->type != BOX_TABLE || !s->border_collapse) web_paint_border(p, u.s, u.r, u.border, 0);
    web_lay_down(p, &u);
    if (b->slices && s->rule_width.v > 0)
        for (int i = 1; i < b->slices->n; i++) {
            const Slices *c = b->slices;
            Slice q = web_slice(c, i);
            RectF rule = {x + q.x + (c->rtl ? c->w + c->gap / 2 : -c->gap / 2) - s->rule_width.v / 2, y + q.y, s->rule_width.v, q.h};
            if (i % c->rows.per) web_paint_edge(p, rule, 1, s->rule_style, web_color(s->rule_color, s));
        }
}

/* ---- lines ------------------------------------------------------------------------------ */

static void inline_box(Painter *p, const Box *block, const Line *l, const Frag *f, float x, float y) {
    const Box *b = f->box;
    const Style *s = b->style;
    if (s->visibility != VIS_VISIBLE || p->ink_only) return;
    float edge[4], pad[4];
    memcpy(edge, b->border, sizeof(edge));
    memcpy(pad, b->pad, sizeof(pad));
    if (!f->first) edge[3] = pad[3] = 0;
    if (!f->last) edge[1] = pad[1] = 0;
    RectF r = {x + f->x, y + f->y, f->w, f->h};
    int cut = (f->first ? 0 : 8) | (f->last ? 0 : 2);
    if (s->orient) cut = s->orient == OR_CCW ? (cut & 2 ? 1 : 0) | (cut & 8 ? 4 : 0) : (cut & 8 ? 1 : 0) | (cut & 2 ? 4 : 0);
    Upright u;
    web_stand_up(p, s, r, edge, pad, &u);
    web_paint_shadows(p, u.s, u.r, u.border, 0);
    web_paint_background(p, u.s, u.r, u.border, u.pad, 0);
    if (web_clips_to_text(s)) {
        web_lay_down(p, &u);
        through_letters(p, block, l, b, r, edge, pad, x, y);
        web_stand_up(p, s, r, edge, pad, &u);
    }
    web_paint_border(p, u.s, u.r, u.border, cut);
    web_paint_outline(p, u.s, u.r);
    web_lay_down(p, &u);
}

/* The box with an effect that holds this one and is itself just inside `within`. */
static const Box *effect_over(const Box *b, const Box *within, const Box *block) {
    const Box *found = NULL;
    for (; b && b != within && b != block; b = b->parent)
        if (b->type == BOX_INLINE && web_has_effect(b->style)) found = b;
    return b == within || !within ? found : NULL;
}

static int inside(const Box *b, const Box *within) {
    while (b && b != within) b = b->type == BOX_INLINE || b->type == BOX_TEXT || b->atomic ? b->parent : NULL;
    return b != NULL;
}

static void paint_line(Painter *p, const Box *b, const Line *l, const Box *within, float x, float y) {
    const Inline *in = b->inl;
    for (int i = l->f0; i < l->f1; i++) {
        const Frag *f = &in->frags[i];
        if (within && !inside(f->box, within)) continue;
        if (in->effects && !p->ink_only) {
            const Box *e = effect_over(f->box, within, b);
            if (e) { /* everything of it in the line at once */
                int k = l->f0;
                float r[4] = {1e9f, 1e9f, -1e9f, -1e9f};
                while (k < i && !inside(in->frags[k].box, e)) k++;
                if (k < i) continue;
                for (; k < l->f1; k++)
                    if (in->frags[k].box == e) f = &in->frags[k], r[0] = K_MIN(r[0], f->x), r[1] = K_MIN(r[1], f->y), r[2] = K_MAX(r[2], f->x + f->w), r[3] = K_MAX(r[3], f->y + f->h);
                if (r[0] > r[2]) continue;
                RectF box = {x + r[0], y + r[1], r[2] - r[0], r[3] - r[1]}, ink = box;
                float m = web_filter_reach(e->style) + e->style->font_size * 2;
                ink.x -= m, ink.y -= m, ink.w += 2 * m, ink.h += 2 * m;
                Effect fx;
                if (web_effect_begin(p, e->style, box, e, web_device_rect(p, ink), &fx)) paint_line(p, b, l, e, x, y);
                web_effect_end(p, &fx);
                continue;
            }
        }
        if (f->type == FRAG_BOX) {
            inline_box(p, b, l, f, x, y);
        } else if (f->type == FRAG_OBJECT) {
            if (f->box->positioned || f->box->stacking) continue;
            paint_group(p, f->box, x + f->box->x, y + f->box->y, 0);
        } else {
            web_paint_text(p, b, f, x, y);
        }
    }
}

static void paint_lines(Painter *p, const Box *b, float x, float y) {
    const Inline *in = b->inl;
    int lo = 0, hi = in ? in->nlines : 0;
    /* lines go down the page: find the first that may be visible */
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        const Line *l = &in->lines[mid];
        if (y + l->y + l->h * 2 + b->style->font_size * 4 < p->clip[1]) lo = mid + 1;
        else hi = mid;
    }
    for (int k = lo; in && k < in->nlines; k++) {
        const Line *l = &in->lines[k];
        if (y + l->y - l->h - b->style->font_size * 4 > p->clip[3]) break;
        if (web_painter_stop(p)) return;
        paint_line(p, b, l, NULL, x, y);
    }
}

/* ---- the order of things ------------------------------------------------------------------ */

static void paint_layers(Painter *p, const Box *sc, float x, float y, int lo, int hi);
static int lowest(const Box *sc);

static void children_phase(Painter *p, const Box *b, float x, float y, int phase) {
    for (const Box *c = b->first; c; c = c->next) {
        if (c->positioned || c->stacking || c->abs) continue;
        float cx = x + c->x, cy = y + c->y;
        if (c->type == BOX_INLINE) { /* only for the floats inside */
            if (phase == PHASE_FLOATS) children_phase(p, c, x, y, phase);
            continue;
        }
        if (c->type == BOX_TEXT || c->atomic || !visible(p, c, cx, cy)) continue;
        if (c->flt || c->note) {
            if (phase == PHASE_FLOATS) paint_group(p, c, cx, cy, 0);
            continue;
        }
        paint_phase(p, c, cx, cy, phase);
    }
}

/* Contents of a columns container, one slice after another. */
static void paint_slices(Painter *p, const Box *b, float x, float y, int phase) {
    const Slices *s = b->slices;
    KMat m = p->m;
    for (int k = 0; k < s->n; k++) {
        Slice q = web_slice(s, k);
        int col = k % s->rows.per;
        KClipState save = k_canvas_save(p->c);
        if (s->n > 1) {
            RectF r = {x + q.x - s->gap / 2, y + q.y, s->w + s->gap, q.h};
            if (col == (s->rtl ? K_MIN(s->rows.per, s->n) - 1 : 0)) r.x -= 1000, r.w += 1000;
            if (s->rtl ? !col : col == s->rows.per - 1 || k == s->n - 1) r.w += 1000;
            k_canvas_clip_rect(p->c, web_device_rect(p, r));
        }
        p->m = k_mat_mul(k_mat(1, 0, 0, 1, x + q.x, y + q.y - q.from), m);
        web_painter_update(p);
        if (p->clip[0] < p->clip[2]) {
            if (phase == PHASE_BLOCKS && b->nlayers && lowest(b) < 0) paint_layers(p, b, 0, 0, lowest(b), -1);
            if (phase == PHASE_INLINE && b->lines) paint_lines(p, b, 0, 0);
            else children_phase(p, b, 0, 0, phase);
            if (phase == PHASE_INLINE && b->nlayers) paint_layers(p, b, 0, 0, 0, 0x7FFFFFFE);
        }
        k_canvas_restore(p->c, save);
        p->m = m;
    }
    web_painter_update(p);
}

static void repeated_headers(Painter *p, const Box *b, float x, float y) {
    const Table *t = b->table;
    for (int i = 0; i < t->nheads; i++) {
        float first = t->header_rows ? t->row_box[0]->parent->y : 0;
        for (const Box *g = b->first; g; g = g->next) {
            if (g->style->display != DISP_HEADER_GROUP) continue;
            float gy = y + t->heads[i] + g->y - first;
            if (gy > p->clip[3] || gy + g->h < p->clip[1]) continue;
            paint_phase(p, g, x + g->x, gy, PHASE_BLOCKS);
            paint_phase(p, g, x + g->x, gy, PHASE_INLINE);
            for (const Box *r = g->first; r && b->style->border_collapse; r = r->next)
                for (const Box *c = r->first; c; c = c->next)
                    for (int side = 0; c->cell && side < 4; side++) {
                        const Edge *e = &c->cell->edge[side];
                        float cx = x + g->x + r->x + c->x, cy = gy + r->y + c->y;
                        if (e->w <= 0 || e->style <= BS_HIDDEN) continue;
                        RectF q = side & 1 ? (RectF){cx + (side == 1 ? c->w : 0) - e->w / 2, cy, e->w, c->h}
                                           : (RectF){cx, cy + (side == 2 ? c->h : 0) - e->w / 2, c->w, e->w};
                        web_paint_edge(p, q, side, e->style, web_color(e->color, e->from));
                    }
        }
    }
}

static void paint_contents(Painter *p, const Box *b, float x, float y, int phase) {
    if (b->type == BOX_REPLACED) {
        RectF r = {x, y, b->w, b->h};
        if (phase == PHASE_INLINE && b->style->visibility == VIS_VISIBLE && !p->ink_only) paint_replaced(p, b, r);
        return;
    }
    if (b->type == BOX_TURN) {
        if (phase != PHASE_INLINE) return;
        KMat m = p->m;
        p->m = k_mat_mul(k_mat_mul(web_turn_mat(b), k_mat(1, 0, 0, 1, x, y)), m);
        web_painter_update(p);
        paint_group(p, b->first, 0, 0, 1);
        p->m = m;
        web_painter_update(p);
        return;
    }
    if (b->slices) {
        paint_slices(p, b, x, y, phase);
        return;
    }
    if (b->marker_box && phase == PHASE_INLINE && b->style->visibility == VIS_VISIBLE)
        paint_lines(p, b->marker_box, x + b->marker_box->x, y + b->marker_box->y);
    if (b->table)
        for (const Box *c = b->table->captions; c; c = c->next) paint_phase(p, c, x + c->x, y + c->y, phase);
    if (b->type == BOX_MATH && phase == PHASE_INLINE && b->style->visibility == VIS_VISIBLE) web_paint_math(p, b, x, y);
    if (b->type == BOX_MATH && b->math->stretched) return;
    if (b->type == BOX_RUBY || b->type == BOX_MATH) { /* small blocks */
        if (phase == PHASE_INLINE)
            for (const Box *c = b->first; c; c = c->next) paint_group(p, c, x + c->x, y + c->y, 0);
        return;
    }
    if (b->lines) {
        if (phase == PHASE_INLINE) paint_lines(p, b, x, y);
        else if (phase == PHASE_FLOATS) children_phase(p, b, x, y, phase);
        return;
    }
    children_phase(p, b, x, y, phase);
    if (b->table && phase == PHASE_BLOCKS && b->style->border_collapse) collapsed_borders(p, b, x, y);
    if (b->table && phase == PHASE_INLINE && b->table->nheads) repeated_headers(p, b, x, y);
}

static int clips(const Box *b) {
    return b->style->overflow_x != OVER_VISIBLE && b->type != BOX_REPLACED && b->type != BOX_ROW && b->type != BOX_ROW_GROUP;
}

static void paint_phase(Painter *p, const Box *b, float x, float y, int phase) {
    if (web_painter_stop(p) || p->depth > WEB_MAX_NESTING) return;
    p->depth++;
    if (phase == PHASE_BLOCKS) paint_decorations(p, b, x, y);
    if (clips(b)) {
        KClipState save = k_canvas_save(p->c);
        RectF r = {x, y, b->w, b->h};
        clip_to(p, b->style, r, b->border, 1);
        if (p->clip[0] < p->clip[2]) paint_contents(p, b, x, y, phase);
        k_canvas_restore(p->c, save);
        web_painter_update(p);
    } else {
        paint_contents(p, b, x, y, phase);
    }
    if (phase == PHASE_INLINE && b->style->outline_width.v > 0 && !p->ink_only) {
        RectF r = {x, y, b->w, b->h};
        outline(p, b->style, r);
    }
    p->depth--;
}

/* Paints the positioned descendants with a z-index in [lo, hi]. */
static void paint_layers(Painter *p, const Box *sc, float x, float y, int lo, int hi) {
    int z = lo;
    while (z <= hi) { /* few distinct values: look for the next one each time */
        int next = 0x7FFFFFFF;
        for (int i = 0; i < sc->nlayers; i++) {
            const Box *l = sc->layers[i];
            int v = l->style->z_index.is_auto || !l->positioned ? 0 : l->style->z_index.z;
            if (v > z && v < next) next = v;
            if (v != z) continue;
            float lx = x, ly = y;
            KClipState save = k_canvas_save(p->c);
            int clipped = 0, hops = 0;
            for (const Box *q = l; q && q != sc && hops < 4 * WEB_MAX_NESTING; q = q->parent, hops++) lx += q->x, ly += q->y;
            /* containers between here and there still clip it */
            float ox = lx, oy = ly;
            int abs = l->abs;
            for (const Box *q = l; q && q != sc && hops-- > 0; q = q->parent) {
                if (q != l && clips(q) && (!abs || q->positioned)) {
                    RectF r = {ox, oy, q->w, q->h};
                    clip_to(p, q->style, r, q->border, 1);
                    clipped = 1;
                }
                if (q != l && q->positioned) abs = q->abs;
                ox -= q->x;
                oy -= q->y;
            }
            if (visible(p, l, lx, ly)) paint_group(p, l, lx, ly, 1);
            k_canvas_restore(p->c, save);
            if (clipped) web_painter_update(p);
        }
        if (next == 0x7FFFFFFF) break;
        z = next;
    }
}

static int lowest(const Box *sc) {
    int z = 0;
    for (int i = 0; i < sc->nlayers; i++)
        if (sc->layers[i]->positioned && !sc->layers[i]->style->z_index.is_auto) z = K_MIN(z, sc->layers[i]->style->z_index.z);
    return z;
}

static void group_contents(Painter *p, const Box *b, float x, float y) {
    paint_decorations(p, b, x, y);
    KClipState save = k_canvas_save(p->c);
    int clip = clips(b);
    if (clip) {
        RectF r = {x, y, b->w, b->h};
        clip_to(p, b->style, r, b->border, 1);
    }
    if (p->clip[0] < p->clip[2]) {
        int layers = b->nlayers && !b->slices, low = layers ? lowest(b) : 0; /* columns paint their own */
        if (low < 0) paint_layers(p, b, x, y, low, -1);
        paint_contents(p, b, x, y, PHASE_BLOCKS);
        paint_contents(p, b, x, y, PHASE_FLOATS);
        paint_contents(p, b, x, y, PHASE_INLINE);
        if (layers) paint_layers(p, b, x, y, 0, 0x7FFFFFFE);
    }
    k_canvas_restore(p->c, save);
    if (clip) web_painter_update(p);
    RectF r = {x, y, b->w, b->h};
    outline(p, b->style, r);
}

static void paint_group(Painter *p, const Box *b, float x, float y, int layer) {
    const Style *s = b->style;
    if (web_painter_stop(p) || p->depth > WEB_MAX_NESTING || !visible(p, b, x, y)) return;
    if (b->type == BOX_INLINE) return; /* a relative inline box: painted with its line, slightly out of order */
    (void)layer;
    p->depth++;
    KMat m = p->m;
    int moved = s->transform.n > 0 || b->tcy, effect = !p->ink_only && web_has_effect(s);
    RectF ink = {x + b->ink[0], y + b->ink[1], b->ink[2] - b->ink[0], b->ink[3] - b->ink[1]};
    KRect device = web_device_rect(p, ink);
    if (b->tcy) { /* turned back against the sideways page, around its centre */
        float cx = b->w / 2, cy = b->h / 2;
        p->m = k_mat_mul(k_mat(0, -1, 1, 0, x + cx - cy, y + cx + cy), p->m);
    } else if (moved) {
        p->m = k_mat_mul(k_mat_mul(web_box_transform(b), k_mat(1, 0, 0, 1, x, y)), p->m);
    }
    if (moved) x = y = 0;
    if (effect) {
        RectF box = {x, y, b->w, b->h};
        Effect fx;
        if (web_effect_begin(p, s, box, b, device, &fx)) group_contents(p, b, x, y);
        web_effect_end(p, &fx);
    } else {
        if (moved) web_painter_update(p);
        group_contents(p, b, x, y);
    }
    p->m = m;
    if (moved || effect) web_painter_update(p);
    p->depth--;
}

void web_paint_box(Painter *p, const Box *b, float x, float y) {
    float vw = p->vw, vh = p->vh;
    p->vw = p->vh = 0;
    paint_group(p, b, x, y, 1);
    p->vw = vw;
    p->vh = vh;
}

/* ---- the document ------------------------------------------------------------------------------ */

void web_doc_paint(const WebDoc *d, KCanvas *c, KMat m, const volatile long *cancel) {
    Painter p;
    memset(&p, 0, sizeof(p));
    p.d = d;
    p.c = c;
    p.m = m;
    p.cancel = cancel;
    if (d->is_image) {
        if (d->svg) web_svg_paint(&p, d->svg, m, d->width, d->height);
        return;
    }
    web_painter_update(&p);
    RectF page = {0, 0, d->width, d->height};
    if (d->canvas_style) web_paint_canvas(&p, d->canvas_style, page);
    if (!d->vertical) {
        paint_group(&p, d->root_box, 0, 0, 1);
        return;
    }
    /* each slice of the strip is a screenful of vertical lines */
    for (int k = 0; k < d->pages; k++) {
        float top = (float)k * d->view.height, from;
        KClipState save = k_canvas_save(c);
        RectF r = {0, top, d->view.width, d->view.height};
        p.m = m;
        k_canvas_clip_rect(c, web_device_rect(&p, r));
        p.m = k_mat_mul(web_strip_mat(d, k, &from), m);
        web_painter_update(&p);
        if (p.clip[0] < p.clip[2]) {
            /* keep lines of the next slice out of the margin */
            KClipState inner = k_canvas_save(c);
            RectF strip = {0, from, d->view.height, d->page_h};
            k_canvas_clip_rect(c, web_device_rect(&p, strip));
            web_painter_update(&p);
            paint_group(&p, d->root_box, 0, 0, 1);
            k_canvas_restore(c, inner);
        }
        k_canvas_restore(c, save);
    }
}
