/* Boxes one under another: widths, collapsing margins, floats, page breaks. */
#include "web/svg/svg.h"

/* ---- pages ------------------------------------------------------------------- */

int web_page_of(const Layout *L, float fy) {
    const Rows *r = L->rows;
    if (L->page_h <= 0) return 0;
    if (!r) return (int)(K_CLAMP(fy / L->page_h, 0, 1e6f) + 0.0005f);
    int row = 0;
    float top = r->first * (float)r->per, h = r->first;
    if (r->n != 1 && fy >= top - 0.01f) {
        row = 1 + (int)(K_CLAMP((fy - top) / (r->mid * (float)r->per), 0, 1e5f) + 0.0005f);
        if (r->n) row = K_MIN(row, r->n - 1);
        fy -= top + (float)(row - 1) * r->mid * (float)r->per;
        h = r->n && row == r->n - 1 ? r->last : r->mid;
    }
    int k = (int)(K_CLAMP(fy / h, 0, 1e6f) + 0.0005f);
    return row * r->per + (r->n && row == r->n - 1 ? k : K_MIN(k, r->per - 1));
}

float web_page_start(const Layout *L, int page) {
    const Rows *r = L->rows;
    if (!r) return (float)page * L->page_h;
    int row = page / r->per;
    if (r->n) row = K_MIN(row, r->n - 1);
    if (!row) return (float)page * r->first;
    return (r->first + (float)(row - 1) * r->mid) * (float)r->per + (float)(page - row * r->per) * (r->n && row == r->n - 1 ? r->last : r->mid);
}

static float page_end(const Layout *L, int page) {
    const WebDoc *d = L->d;
    float end = web_page_start(L, page + 1);
    if (L->notes_ok && page < d->nreserve) end -= K_MIN(d->reserve[page], L->page_h * 0.8f);
    return end;
}

float web_page_left(Layout *L, float fy) { return page_end(L, web_page_of(L, fy)) - fy; }

static float page_start_after(const Layout *L, float fy) { return web_page_start(L, web_page_of(L, fy) + 1); }
static int at_page_start(const Layout *L, float fy) { return fy - web_page_start(L, web_page_of(L, fy)) < 0.05f; }

float web_avoid_break(Layout *L, float fy, float h) {
    if (L->page_h <= 0 || fy < 0 || h <= web_page_left(L, fy) + 0.05f || at_page_start(L, fy)) return 0;
    if (h > L->page_h) return 0; /* does not fit anywhere: leave it where it is */
    return page_start_after(L, fy) - fy;
}

/* ---- margins -------------------------------------------------------------------- */

static int open_top(const Box *b) { return !b->bfc && b->pad[0] == 0 && b->border[0] == 0; }

/* Margins that collapse at the top of a box: its own and those of its first
 * descendants. */
static Strut top_strut(Box *b, float cb_w) {
    Strut s = {0, 0};
    for (int guard = 0; b && guard < WEB_MAX_NESTING; guard++) {
        web_resolve_edges(b, cb_w);
        web_strut_add(&s, b->margin[0]);
        if (b->through) web_strut_add(&s, b->margin[2]);
        if (!open_top(b) || (b->lines && b->has_content) || b->type != BOX_BLOCK) break;
        Box *c = b->first;
        for (; c && !b->lines; c = c->next) {
            if (!web_in_flow(c)) continue;
            if (c->style->clear) return s;
            if (!c->through) break;
            web_strut_join(&s, top_strut(c, cb_w));
        }
        b = b->lines ? NULL : c;
    }
    return s;
}

/* Finds the boxes whose top and bottom margins touch. */
static void mark_through(Box *b, int depth) {
    const Style *s = b->style;
    int through = !b->bfc && b->type == BOX_BLOCK && !b->marker_box && !(b->lines && b->has_content);
    for (int i = 0; i < 4; i += 2)
        if (s->padding[i].v != 0 || css_has_pct(s->padding[i]) || s->border_width[i].v > 0) through = 0;
    if (css_is_len(s->height) && (s->height.v != 0 || css_has_pct(s->height))) through = 0;
    if (css_is_len(s->min_height) && (s->min_height.v != 0 || css_has_pct(s->min_height))) through = 0;
    if (s->aspect > 0) through = 0;
    for (Box *c = b->first; c && depth < WEB_MAX_NESTING; c = c->next) {
        mark_through(c, depth + 1);
        if (!b->lines && web_in_flow(c) && !c->through) through = 0;
    }
    if (b->table)
        for (Box *c = b->table->captions; c; c = c->next) mark_through(c, depth + 1);
    b->through = (u8)through;
}

/* ---- widths ------------------------------------------------------------------------- */

static float used_width(Layout *L, Box *b, float cb_w, const Place *p) {
    const Style *s = b->style;
    float w = p->force_w;
    if (w >= 0) return K_MAX(w, web_edges(b, 0));
    w = web_definite(b, s->width, cb_w, 0);
    if (w < 0 && s->aspect > 0) {
        float h = web_definite(b, s->height, p->cb_h, 1);
        if (h >= 0) w = (h - web_edges(b, 1)) * s->aspect + web_edges(b, 0);
    }
    if (w < 0) {
        float avail = cb_w - b->margin[1] - b->margin[3];
        if (p->shrink || (s->width.kind >= L_MIN_CONTENT && s->width.kind <= L_FIT_CONTENT)) {
            float m1 = b->margin[1], m3 = b->margin[3];
            web_intrinsic(L, b);
            web_resolve_edges(b, cb_w); /* intrinsic sizes ignore percentages */
            b->margin[1] = m1;
            b->margin[3] = m3;
            w = s->width.kind == L_MIN_CONTENT ? b->min_w : s->width.kind == L_MAX_CONTENT ? b->max_w
              : K_MIN(K_MAX(b->min_w, avail), b->max_w);
        } else {
            w = avail;
        }
    }
    return K_MAX(web_clamp_size(b, w, cb_w, p->cb_h, 0), web_edges(b, 0));
}

/* ---- one box -------------------------------------------------------------------------- */

static void place_marker(Layout *L, Box *b) {
    Box *m = b->marker_box;
    Place p = web_place();
    p.shrink = 1;
    web_layout_box(L, m, 1e5f, &p);
    float line = web_box_baseline(b, 0), own = web_box_baseline(m, 0);
    m->y = line >= 0 && own >= 0 ? line - own : web_inner_y(b);
    m->x = b->style->direction == DIR_RTL ? b->w - b->border[1] - b->pad[1] : web_inner_x(b) - m->w;
}

/* Flex and grid containers size their items in several passes, which at every
 * level of nesting multiplies the work. A box asked for what it already has can
 * stay as it is; that includes forcing on it the height it came to by itself. */
static int settled(Layout *L, Box *b, float cb_w, const Place *p) {
    float now[5] = {cb_w, p->cb_h, p->force_w, p->force_h, (float)p->shrink};
    const Style *s = b->style;
    int can = !p->bfc && p->fy < 0 && L->page_h <= 0;
    if (can && b->settled && now[0] == b->asked[0] && now[2] == b->asked[2] && now[4] == b->asked[4] &&
        (now[3] == b->asked[3] || (b->asked[3] < 0 && now[3] == b->h)) &&
        (now[1] == b->asked[1] || !(css_has_pct(s->height) || css_has_pct(s->min_height) || css_has_pct(s->max_height)))) return 1;
    b->settled = (u8)can;
    memcpy(b->asked, now, sizeof(now));
    return 0;
}

void web_layout_box(Layout *L, Box *b, float cb_w, const Place *p) {
    const Style *s = b->style;
    web_resolve_edges(b, cb_w);
    if (b->type != BOX_REPLACED && settled(L, b, cb_w, p)) return;
    memset(&b->below, 0, sizeof(b->below));
    web_strut_add(&b->below, b->margin[2]);
    b->push = 0;
    if (L->depth >= WEB_MAX_NESTING || ++L->budget > 4000000) { /* nesting multiplies the work: stop somewhere */
        b->w = b->h = 0;
        return;
    }
    L->depth++;
    if (s->deco_line) web_face_primary(L->d, s); /* painting, on many threads, must find the font ready */
    float fy = p->bfc ? (p->bfc->fy < 0 ? -1 : p->bfc->fy + p->by) : p->fy;
    if (b->type == BOX_REPLACED) {
        b->w = web_replaced_size(b, cb_w, p->cb_h, &b->h);
        if (p->force_w >= 0) {
            int keep = !css_is_len(s->height) && b->repl->ratio > 0;
            b->w = K_MAX(p->force_w, web_edges(b, 0));
            if (keep) b->h = (b->w - web_edges(b, 0)) / b->repl->ratio + web_edges(b, 1);
        }
        if (p->force_h >= 0) b->h = p->force_h;
        L->depth--;
        return;
    }
    if (b->type == BOX_RUBY || b->type == BOX_TURN || b->type == BOX_MATH) {
        if (b->type == BOX_MATH) web_layout_math(L, b);
        else if (b->type == BOX_RUBY) web_layout_ruby(L, b);
        else web_layout_turn(L, b, cb_w, p);
        L->depth--;
        return;
    }
    if (b->type == BOX_TABLE) {
        b->h = web_layout_table(L, b, cb_w, p, fy);
        web_layout_abs(L, b);
        L->depth--;
        return;
    }
    b->w = used_width(L, b, cb_w, p);
    float ex = web_edges(b, 0), ey = web_edges(b, 1), w = b->w - ex, h = p->force_h;
    if (h < 0) {
        h = web_definite(b, s->height, p->cb_h, 1);
        if (h < 0 && s->aspect > 0) h = w / s->aspect + ey;
        if (h >= 0) h = web_clamp_size(b, h, cb_w, p->cb_h, 1);
    }
    float inner_h = h < 0 ? -1 : K_MAX(h - ey, 0), content;
    float cfy = fy < 0 ? -1 : fy + web_inner_y(b);
    if (b->type == BOX_FLEX) {
        content = web_layout_flex(L, b, w, inner_h, cfy);
    } else if (b->type == BOX_GRID) {
        content = web_layout_grid(L, b, w, inner_h, cfy);
    } else if (b->slices) {
        content = web_layout_columns(L, b, w, inner_h, cfy);
    } else if (p->bfc) {
        content = web_layout_flow(L, b, w, inner_h, p->bfc, p->bx, p->by);
    } else {
        Bfc f;
        memset(&f, 0, sizeof(f));
        f.fy = fy;
        content = web_layout_flow(L, b, w, inner_h, &f, 0, 0);
        content = K_MAX(content, web_float_bottom(&f) - web_inner_y(b));
        web_bfc_free(&f);
    }
    if (b->marker_box) {
        place_marker(L, b);
        if (content <= 0) content = b->marker_box->h;
    }
    if (s->container_type == CT_SIZE) content = 0;
    b->h = h >= 0 ? h : web_clamp_size(b, content + ey, cb_w, p->cb_h, 1);
    if (b->cell) b->cell->content_h = content + ey;
    web_layout_abs(L, b);
    L->depth--;
}

/* ---- flow ------------------------------------------------------------------------------------ */

/* Horizontal position of a box of known width; settles automatic margins. */
static float block_x(const Box *parent, Box *c, float x0, float x1) {
    const Style *s = c->style;
    int left = s->margin[3].kind == L_AUTO, right = s->margin[1].kind == L_AUTO;
    float room = x1 - x0 - c->w - c->margin[1] - c->margin[3];
    if (room > 0 && (left || right)) {
        if (left) c->margin[3] = right ? room / 2 : room;
        if (right) c->margin[1] = left ? room / 2 : room;
    } else if (room > 0 && (parent->style->text_align == TA_CENTER_BLOCKS || (c->type == BOX_REPLACED && c->repl->centred))) {
        return x0 + c->margin[3] + room / 2;
    } else if (parent->style->direction == DIR_RTL) {
        return x1 - c->margin[1] - c->w;
    }
    return x0 + c->margin[3];
}

static int forces_break(const Box *c) {
    for (int guard = 0; c && guard < WEB_MAX_NESTING; guard++) {
        if (c->style->break_before >= BRK_ALWAYS) return 1;
        if (c->type != BOX_BLOCK || c->lines) return 0;
        c = c->first;
        while (c && !web_in_flow(c)) c = c->next;
    }
    return 0;
}

static int forces_break_after(const Box *c) {
    for (int guard = 0; c && guard < WEB_MAX_NESTING; guard++) {
        if (c->style->break_after >= BRK_ALWAYS) return 1;
        if (c->type != BOX_BLOCK || c->lines) return 0;
        c = c->last;
        while (c && !web_in_flow(c)) c = c->prev;
    }
    return 0;
}

float web_layout_flow(Layout *L, Box *b, float w, float cb_h, Bfc *bfc, float bx, float by) {
    if (b->lines) return web_layout_lines(L, b, w, bfc, bx, by);
    float x0 = web_inner_x(b), y0 = web_inner_y(b), y = 0;
    int absorb = open_top(b), at_top = 1;
    int paged = L->page_h > 0 && bfc->fy >= 0;
    Strut st = {0, 0};
    /* start of the run of boxes that must stay with the next one */
    struct { Box *box; float y; Strut st; int top, n[2]; } keep = {NULL, 0, {0, 0}, 0, {0, 0}};
    Box *moved = NULL; /* already sent to a new page together with its followers */
    int must_break = 0;

    for (Box *c = b->first; c;) {
        float edge = y + (at_top && absorb ? 0 : web_strut(st));
        if (c->abs) {
            c->static_x = x0;
            c->static_y = y0 + edge;
            c = c->next;
            continue;
        }
        if (c->flt) {
            web_place_float(L, c, w, bfc, bx + x0, by + y0 + edge);
            c->x -= bx;
            c->y -= by;
            float dx, dy;
            web_relative_offset(c, w, cb_h, &dx, &dy);
            c->x += dx;
            c->y += dy;
            c = c->next;
            continue;
        }
        if (paged && c != moved && !(keep.box && c->prev && c->prev->style->break_after == BRK_AVOID)) {
            keep.box = c;
            keep.y = y;
            keep.st = st;
            keep.top = at_top;
            for (int i = 0; i < 2; i++) keep.n[i] = bfc->n[i];
        }
        Strut top = top_strut(c, w);
        float pos = edge;
        if (!(at_top && absorb) || c->style->clear) {
            Strut joined = st;
            web_strut_join(&joined, top);
            pos = y + web_strut(joined);
        }
        if (c->style->clear) pos = K_MAX(pos, web_float_clear(bfc, c->style->clear) - by - y0);
        if (paged && !c->through) {
            float fy = bfc->fy + by + y0 + pos, start = bfc->fy + by + y0 + y;
            if ((must_break || forces_break(c)) && !at_page_start(L, start)) {
                float gap = page_start_after(L, start) - start;
                pos = y + gap + (c->style->break_before >= BRK_ALWAYS ? K_MAX(web_strut(top), 0) : 0);
            } else if (c == moved && !at_page_start(L, fy)) {
                pos += page_start_after(L, fy) - fy;
            }
            must_break = 0;
        }

        Place p = web_place();
        p.cb_h = cb_h;
        float cx = 0, left = 0, right = w;
        int shifted = 0;
        for (int pass = 0; pass < 4; pass++) {
            web_resolve_edges(c, w);
            if (c->bfc) {
                /* may not overlap floats: goes beside them or below */
                float need = -1;
                for (int guard = 0; bfc->n[0] + bfc->n[1] && guard < 1000; guard++) {
                    float a = bx + x0, z = a + w, ay = by + y0 + pos;
                    web_float_edges(bfc, ay, 1, &a, &z);
                    left = a - bx - x0;
                    right = z - bx - x0;
                    if (left <= 0 && right >= w) break;
                    if (need < 0) {
                        need = web_definite(c, c->style->width, w, 0);
                        if (need < 0) {
                            web_intrinsic(L, c);
                            web_resolve_edges(c, w);
                            need = c->type == BOX_TABLE || c->type == BOX_REPLACED || c->type == BOX_TURN ? c->max_w : K_MAX(c->min_w, K_MIN(c->max_w, 80));
                            need = K_MIN(need, w);
                        }
                    }
                    if (K_MAX(right - left, 0) + 0.01f >= need) break;
                    float next = web_float_next(bfc, ay);
                    if (next <= ay) break;
                    pos = next - by - y0;
                    left = 0;
                    right = w;
                }
                if (left > 0) c->margin[3] = K_MAX(c->margin[3] - left, 0);
                p.fy = paged ? bfc->fy + by + y0 + pos : -1;
                p.force_w = -1;
                float m1 = c->margin[1], m3 = c->margin[3];
                if ((left > 0 || right < w) && c->type != BOX_TABLE && c->type != BOX_REPLACED && c->type != BOX_TURN && c->style->width.kind == L_AUTO)
                    p.force_w = K_MAX(web_clamp_size(c, right - left - m1 - m3, w, cb_h, 0), 0);
                web_layout_box(L, c, w, &p);
                c->margin[3] = m3;
                cx = block_x(b, c, left, right);
            } else {
                c->w = used_width(L, c, w, &p);
                cx = block_x(b, c, 0, w);
                p.bfc = bfc;
                p.bx = bx + x0 + cx;
                p.by = by + y0 + pos;
                p.force_w = c->w;
                web_layout_box(L, c, w, &p);
            }
            if (!paged || c->through) break;
            float fy = bfc->fy + by + y0 + pos, shift = 0;
            if (c->push > 0) shift = c->push;
            else if (c->type == BOX_REPLACED || c->style->break_inside == BRK_AVOID) shift = web_avoid_break(L, fy, c->h);
            if (shift <= 0 || pass == 3) break;
            shifted = 1;
            if (at_top && b->parent) b->push = K_MAX(b->push, shift); /* the box goes with its first child */
            if (!keep.top && keep.box && keep.box != c && keep.box != moved) break;
            pos += shift;
        }
        if (shifted && keep.box && keep.box != c && keep.box != moved && !keep.top) {
            /* the boxes before were to stay with this one: start again from them */
            c = moved = keep.box;
            y = keep.y;
            st = keep.st;
            at_top = keep.top;
            for (int i = 0; i < 2; i++) bfc->n[i] = K_MIN(bfc->n[i], keep.n[i]);
            continue;
        }
        float dx, dy;
        web_relative_offset(c, w, cb_h, &dx, &dy);
        c->x = x0 + cx + dx;
        c->y = y0 + pos + dy;
        if (c->through) {
            if (!(at_top && absorb)) web_strut_join(&st, top);
        } else {
            y = pos + c->h;
            st = c->below;
            at_top = 0;
            must_break = paged && forces_break_after(c);
        }
        c = c->next;
    }
    if (!b->bfc && b->pad[2] == 0 && b->border[2] == 0 && cb_h < 0) web_strut_join(&b->below, st);
    else y += web_strut(st);
    return K_MAX(y, 0);
}

/* ---- absolutely positioned boxes -------------------------------------------------------------- */

/* cb: rectangle of the containing block, relative to `base`. */
static void layout_abs_box(Layout *L, Box *c, const Box *base, float cx, float cy, float cw, float ch) {
    const Style *s = c->style;
    Place p = web_place();
    float ox = 0, oy = 0; /* from the box that `c` is relative to, up to `base` */
    const Box *flow = NULL;
    int guard = 0;
    for (const Box *q = c->parent; q && q != base && guard < 4 * WEB_MAX_NESTING; q = q->parent, guard++) {
        if (q->type != BOX_INLINE && !flow) flow = q;
        ox += q->x;
        oy += q->y;
    }
    int left = css_is_len(s->inset[3]), right = css_is_len(s->inset[1]), top = css_is_len(s->inset[0]), bottom = css_is_len(s->inset[2]);
    float l = css_px(s->inset[3], cw), r = css_px(s->inset[1], cw), t = css_px(s->inset[0], ch), bt = css_px(s->inset[2], ch);
    float sx = c->static_x + ox, sy = c->static_y + oy;
    web_resolve_edges(c, cw);
    p.cb_h = ch;
    p.shrink = 1;
    float avail = cw;
    if (left && right) {
        avail = K_MAX(cw - l - r, 0);
        if (s->width.kind == L_AUTO && c->type != BOX_REPLACED && c->type != BOX_TABLE)
            p.force_w = K_MAX(web_clamp_size(c, avail - c->margin[1] - c->margin[3], cw, ch, 0), 0);
    } else if (left) {
        avail = cw - l;
    } else if (right) {
        avail = cw - r;
    } else {
        avail = cx + cw - sx;
    }
    if (top && bottom && s->height.kind == L_AUTO && c->type != BOX_REPLACED && c->type != BOX_TABLE)
        p.force_h = K_MAX(web_clamp_size(c, ch - t - bt - c->margin[0] - c->margin[2], cw, ch, 1), 0);
    if (p.force_w < 0 && s->width.kind == L_AUTO && c->type != BOX_REPLACED && c->type != BOX_TABLE) {
        web_intrinsic(L, c);
        web_resolve_edges(c, cw);
        avail = K_MAX(avail - c->margin[1] - c->margin[3], 0);
        p.force_w = web_clamp_size(c, K_MIN(K_MAX(c->min_w, avail), c->max_w), cw, ch, 0);
    }
    web_layout_box(L, c, cw, &p);
    float x, y;
    if (left && right && (s->margin[3].kind == L_AUTO || s->margin[1].kind == L_AUTO)) {
        float room = K_MAX(cw - l - r - c->w - c->margin[1] - c->margin[3], 0);
        x = cx + l + c->margin[3] + (s->margin[3].kind != L_AUTO ? 0 : s->margin[1].kind == L_AUTO ? room / 2 : room);
    } else if (left) {
        x = cx + l + c->margin[3];
    } else if (right) {
        x = cx + cw - r - c->margin[1] - c->w;
    } else {
        x = sx + c->margin[3];
    }
    if (top && bottom && (s->margin[0].kind == L_AUTO || s->margin[2].kind == L_AUTO)) {
        float room = K_MAX(ch - t - bt - c->h - c->margin[0] - c->margin[2], 0);
        y = cy + t + c->margin[0] + (s->margin[0].kind != L_AUTO ? 0 : s->margin[2].kind == L_AUTO ? room / 2 : room);
    } else if (top) {
        y = cy + t + c->margin[0];
    } else if (bottom) {
        y = cy + ch - bt - c->margin[2] - c->h;
    } else {
        y = sy + c->margin[0];
    }
    c->x = x - ox;
    c->y = y - oy;
}

void web_layout_abs(Layout *L, Box *cb) {
    for (Box *c = cb->abs_list; c; c = c->abs_next)
        layout_abs_box(L, c, cb, cb->border[3], cb->border[0], K_MAX(cb->w - cb->border[1] - cb->border[3], 0),
                       K_MAX(cb->h - cb->border[0] - cb->border[2], 0));
}

/* Boxes placed relative to an inline element: the space its fragments cover. */
static void layout_inline_abs(Layout *L, Box *c) {
    Box *cb = c->parent, *flow;
    while (cb && !(cb->type == BOX_INLINE && cb->positioned)) cb = cb->parent;
    for (flow = cb; flow && flow->type == BOX_INLINE;) flow = flow->parent;
    if (!flow) return;
    float r[4] = {0, 0, 0, 0};
    int any = 0;
    for (int i = 0; flow->inl && i < flow->inl->nfrags; i++) {
        const Frag *f = &flow->inl->frags[i];
        if (f->type != FRAG_BOX || f->box != cb) continue;
        if (!any || f->x < r[0]) r[0] = f->x;
        if (!any || f->y < r[1]) r[1] = f->y;
        if (!any || f->x + f->w > r[2]) r[2] = f->x + f->w;
        if (!any || f->y + f->h > r[3]) r[3] = f->y + f->h;
        any = 1;
    }
    layout_abs_box(L, c, flow, r[0] + cb->border[3], r[1] + cb->border[0], K_MAX(r[2] - r[0] - cb->border[1] - cb->border[3], 0),
                   K_MAX(r[3] - r[1] - cb->border[0] - cb->border[2], 0));
}

/* ---- the document ----------------------------------------------------------------------------------- */

void web_layout_foreign(WebDoc *d) {
    for (int i = 0; i < d->nforeign; i++) {
        Box *b = d->foreign[i];
        Layout L;
        Place p = web_place();
        float size[2], view[2] = {d->view.width, d->view.height}, v[4], w, h, ratio;
        const WebNode *svg = b->node->parent;
        while (svg && strcmp(svg->name, "svg")) svg = svg->parent;
        if (svg) {
            web_svg_size(svg, &w, &h, &ratio);
            if (w > 0 && h > 0) view[0] = w, view[1] = h;
            if (web_svg_view_box(svg, v)) view[0] = v[2], view[1] = v[3];
        }
        web_svg_extent(b->node, view, size);
        memset(&L, 0, sizeof(L));
        L.d = d;
        p.force_w = K_CLAMP(size[0], 0, 1e5f);
        p.force_h = K_CLAMP(size[1], 0, 1e5f);
        p.cb_h = p.force_h;
        mark_through(b, 0);
        web_layout_box(&L, b, p.force_w, &p);
        b->x = b->y = 0;
    }
}

void web_layout_doc(WebDoc *d) {
    Layout L;
    memset(&L, 0, sizeof(L));
    L.d = d;
    const WebView *v = &d->view;
    Box *r = d->root_box;
    Style *s = r->style;
    Place p = web_place();
    float W = v->width, em = s->font_size, mx = v->margin_x;
    if (d->vertical) {
        W = v->height;
        L.page_h = K_MAX(v->width - 2 * v->margin_y, 50);
        mx = v->margin_x;
    } else if (v->page_height > 0) {
        L.page_h = v->page_height;
        L.notes_ok = 1;
    } else if (v->column_em > 0) {
        mx = K_MAX(mx, (W - v->column_em * em) / 2);
    }
    if (v->fixed || (!d->text_size && d->pictures && v->page_height <= 0)) mx = 0; /* a cover fills the page */
    if (v->page_height <= 0) {
        float my = v->fixed || mx == 0 || d->vertical ? 0 : v->margin_y;
        for (int i = 0; i < 4; i++) {
            if (css_is_len(s->padding[i])) s->padding[i].v += i & 1 ? mx : my;
        }
    }
    p.force_w = W;
    if (L.page_h > 0) p.fy = 0;
    if (v->fixed) p.force_h = v->height;
    else p.cb_h = v->page_height > 0 ? -1 : v->height;
    mark_through(r, 0);
    web_layout_box(&L, r, W, &p);
    r->x = r->y = 0;
    for (int i = 0; i < d->ninline_abs; i++) layout_inline_abs(&L, d->inline_abs[i]);
    web_place_notes(&L);
    d->width = v->width;
    d->height = r->h;
    if (v->fixed) d->height = v->height;
    if (L.page_h > 0) {
        int pages = K_CLAMP((int)((r->h - 0.5f) / L.page_h) + 1, 1, 100000);
        for (int i = pages; i < d->nreserve; i++)
            if (d->reserve[i] > 0) pages = i + 1;
        d->pages = pages;
        d->page_h = L.page_h;
        d->height = d->vertical ? (float)pages * v->height : (float)pages * L.page_h;
    }
}
