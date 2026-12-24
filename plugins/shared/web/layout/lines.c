/*
 * Lines: chooses where they break, aligns what is on them and leaves the result
 * as fragments. Shaping has already marked where a break is allowed.
 */
#include "web/layout/box.h"

typedef struct Lines {
    Layout *L;
    Box *b;
    Inline *in;
    Bfc *bfc;
    float w, bx, by, x0, y0; /* x0, y0: content corner in the border box */
    float ascent, descent;   /* of the block's own font and line height */
    Box **open;              /* inline boxes open at the current atom */
    int nopen, copen;
    Box *in_open[WEB_MAX_NESTING]; /* those open where the line starts */
    int in_n;
    float *ax, *aw;          /* position and width of the atoms of a line */
    int cax;
    int *order, corder;
} Lines;

static float half_leading(WebDoc *d, const Style *s, float *a, float *b) {
    float gap, h = web_line_height(d, s);
    web_font_extent(d, s, a, b, &gap);
    return (h - *a - *b) / 2;
}

/* Raises (positive) a box over the baseline of its parent. */
static float raise(WebDoc *d, const Box *c, const Style *parent, float above, float below) {
    const Style *s = c->style;
    float a, b, g;
    switch (s->vertical_align.kw) {
    case VA_SUB: return -0.2f * parent->font_size;
    case VA_SUPER: return 0.34f * parent->font_size;
    case VA_LEN: return css_px(s->vertical_align.len, web_line_height(d, s));
    case VA_MIDDLE: {
        const KFontMetrics *m = k_font_metrics(d->faces[web_face_primary(d, parent)]->font);
        float x = m->x_height > 0.1f && m->x_height < 1 ? m->x_height : 0.5f;
        return x * parent->font_size / 2 - (above - below) / 2;
    }
    case VA_TEXT_TOP: web_font_extent(d, parent, &a, &b, &g); return a - above;
    case VA_TEXT_BOTTOM: web_font_extent(d, parent, &a, &b, &g); return below - b;
    }
    return 0;
}

static const Style *parent_style(const Box *c, const Box *block) {
    return c->parent && c->parent->style ? c->parent->style : block->style;
}

/* Room an object takes over and under its own baseline, margins included. */
static void object_extent(const Box *c, float *above, float *below) {
    float h = c->h + c->margin[0] + c->margin[2], base = -1;
    int clipped = c->style->overflow_x != OVER_VISIBLE && c->style->overflow_x != OVER_CLIP;
    if (c->type == BOX_RUBY) base = c->first->y + web_box_baseline(c->first, 0);
    else if (c->type != BOX_REPLACED && !clipped) base = web_box_baseline(c, c->type == BOX_BLOCK);
    *above = base >= 0 ? base + c->margin[0] : h;
    *below = h - *above;
    if (c->tcy) {
        *above = c->style->font_size * 0.88f;
        *below = c->style->font_size * 0.12f;
    }
}

/* ---- footnotes ------------------------------------------------------------------- */

static void forget_notes(WebDoc *d, const Box *owner) {
    int k = 0;
    for (int i = 0; i < d->nnotes; i++) {
        Note *n = &d->notes[i];
        if (n->owner == owner) {
            if (n->page >= 0 && n->page < d->nreserve) d->reserve[n->page] = K_MAX(0, d->reserve[n->page] - n->box->h);
        } else {
            d->notes[k++] = *n;
        }
    }
    d->nnotes = k;
}

static float notes_height(const WebDoc *d, const Box *owner, int line) {
    float h = 0;
    for (int i = d->nnotes; i-- > 0 && d->notes[i].owner == owner;)
        if (d->notes[i].line == line) h += d->notes[i].box->h;
    return h;
}

static void settle_notes(WebDoc *d, const Box *owner, int line, int page) {
    if (page > 100000) return;
    for (int i = d->nnotes; i-- > 0 && d->notes[i].owner == owner;) {
        if (d->notes[i].line != line) continue;
        while (d->nreserve <= page) K_PUSH(d->reserve, d->nreserve, d->creserve, 0);
        if (d->reserve[page] == 0) d->reserve[page] = WEB_NOTE_GAP;
        d->reserve[page] += d->notes[i].box->h;
        d->notes[i].page = page;
    }
}

void web_place_notes(Layout *L) {
    WebDoc *d = L->d;
    float *used = d->nreserve ? k_alloc((size_t)d->nreserve * sizeof(*used)) : NULL;
    for (int i = 0; i < d->nnotes; i++) {
        Note *n = &d->notes[i];
        if (n->page < 0 || n->page >= d->nreserve) continue;
        float y = (float)(n->page + 1) * L->page_h - d->reserve[n->page] + WEB_NOTE_GAP + used[n->page], x = web_inner_x(d->root_box);
        used[n->page] += n->box->h;
        n->y = y;
        for (const Box *q = n->box->parent; q; q = q->parent) x -= q->x, y -= q->y;
        n->box->x = x;
        n->box->y = y;
    }
    k_free(used);
}

/* ---- widths of the atoms ------------------------------------------------------------ */

/* Sizes what is not a glyph. `intrinsic`: 1 narrowest, 2 widest. */
static void measure(Layout *L, Box *b, Atom *v, int n, float w, int intrinsic) {
    for (int i = 0; i < n; i++) {
        Box *c = v[i].box;
        switch (v[i].type) {
        case ATOM_OPEN:
            web_resolve_edges(c, w);
            v[i].adv = c->cont ? 0 : c->margin[3] + c->border[3] + c->pad[3];
            break;
        case ATOM_CLOSE: v[i].adv = c->split ? 0 : c->margin[1] + c->border[1] + c->pad[1]; break;
        case ATOM_OBJECT:
            if (intrinsic) {
                web_intrinsic(L, c);
                v[i].adv = (intrinsic == 1 ? c->min_w : c->max_w) + c->margin[1] + c->margin[3];
            } else {
                Place p = web_place();
                p.shrink = 1;
                p.cb_h = b->parent || L->page_h > 0 ? -1 : L->d->view.height;
                web_layout_box(L, c, w, &p);
                v[i].adv = c->tcy ? c->style->font_size : c->w + c->margin[1] + c->margin[3];
            }
            break;
        case ATOM_ABS:
            if (c->note && !intrinsic && L->notes_ok) {
                Place p = web_place();
                const Box *root = L->d->root_box;
                web_layout_box(L, c, K_MAX(root->w - web_edges(root, 0), 20), &p);
            }
            break;
        }
    }
}

/* Width of a tab at position x of the line; what follows decides for stops that
 * align their text to the right or centre. */
static float tab_width(const Style *s, const Atom *v, int i, int n, float x, float em_space) {
    const CssTab *t = s->tab_stops.v;
    for (int k = 0; k < s->tab_stops.n; k++) {
        if (t[k].at <= x + 0.5f || t[k].align == 'b') continue;
        if (t[k].align != 'r' && t[k].align != 'c' && t[k].align != 'd') return t[k].at - x;
        float after = 0, tail = 0;
        for (int j = i + 1; j < n && v[j].type != ATOM_TAB && v[j].type != ATOM_BREAK; j++) {
            if (v[j].type == ATOM_SHY || v[j].type == ATOM_FLOAT || v[j].type == ATOM_ABS) continue;
            after += v[j].adv;
            tail = v[j].flags & AF_SPACE ? tail + v[j].adv : 0;
        }
        after -= tail;
        return K_MAX(t[k].at - x - (t[k].align == 'c' ? after / 2 : after), 0);
    }
    float every = s->tab_size.kind == L_FR ? s->tab_size.v * em_space : css_px(s->tab_size, 0);
    if (every < 1) return 0;
    float to = ((float)(int)(x / every) + 1) * every;
    return to - x < em_space / 2 ? to + every - x : to - x;
}

void web_lines_intrinsic(Layout *L, Box *b, float *min, float *max) {
    web_shape(L->d, b);
    Inline *in = b->inl;
    const Style *s = b->style;
    float indent = css_px(s->text_indent.len, 0), floats = 0;
    for (int pass = 0; pass < 2; pass++) {
        Atom *v = in->atoms;
        float line = pass ? indent : 0, word = 0, best = 0, tail = 0;
        measure(L, b, v, in->natoms, 0, pass + 1);
        for (int i = 0; i < in->natoms; i++) {
            const Atom *a = &v[i];
            if (a->type == ATOM_FLOAT) {
                web_intrinsic(L, a->box);
                float m = a->box->margin[1] + a->box->margin[3];
                if (pass) floats += a->box->max_w + m;
                else best = K_MAX(best, a->box->min_w + m);
                continue;
            }
            if (a->type == ATOM_BREAK || (!pass && a->flags & AF_BREAK)) {
                best = K_MAX(best, pass ? line - tail : word - tail);
                line = word = tail = 0;
            }
            if (a->type == ATOM_ABS || a->type == ATOM_SHY || a->type == ATOM_BREAK) continue;
            float adv = a->type == ATOM_TAB ? tab_width(s, v, i, in->natoms, line, s->font_size * 0.25f) : a->adv;
            line += adv;
            word += adv;
            tail = (a->flags & (AF_SPACE | AF_KEEP)) == AF_SPACE ? tail + adv : a->type == ATOM_CLOSE || a->type == ATOM_OPEN ? tail : 0;
        }
        best = K_MAX(best, (pass ? line : word) - tail);
        if (pass) *max = K_MAX(best + floats + 0.02f, *min); /* rounding must not cause a break */
        else *min = best + 0.02f;
    }
}

/* ---- one line ---------------------------------------------------------------------------- */

static int is_space(const Atom *a) { return (a->flags & (AF_SPACE | AF_KEEP)) == AF_SPACE; }

/* First atom of the spaces that hang at the end of [from, to). */
static int trim(const Atom *v, int from, int to) {
    int end = to;
    for (int i = to; i-- > from;) {
        if (is_space(&v[i])) end = i;
        else if (v[i].type == ATOM_GLYPH || v[i].type == ATOM_OBJECT || v[i].type == ATOM_TAB) break;
    }
    return end;
}

static void static_position(Lines *q, Box *c, float x, float y) {
    if (css_blockify(c->style->display) == c->style->display && c->style->display == DISP_BLOCK) x = q->x0;
    c->static_x = x;
    c->static_y = y;
}

static void put_float(Lines *q, Box *c, float y) {
    float dx, dy;
    web_place_float(q->L, c, q->w, q->bfc, q->bx + q->x0, q->by + y);
    web_relative_offset(c, q->w, -1, &dx, &dy);
    c->x += dx - q->bx;
    c->y += dy - q->by;
}

static void room(const Lines *q, float y, float *l, float *r) {
    float a = q->bx + q->x0, z = a + q->w;
    web_float_edges(q->bfc, q->by + y, q->ascent + q->descent, &a, &z);
    *l = a - q->bx;
    *r = z - q->bx;
}

/* Extents over and under the baseline of an inline box and what holds it. */
static void grow(float up, float down, float *asc, float *desc) {
    *asc = K_MAX(*asc, up);
    *desc = K_MAX(*desc, down);
}

static float shift_of(Lines *q, int depth) {
    float y = 0;
    for (int i = 0; i < depth; i++) {
        Box *c = q->open[i];
        float a, d;
        if (c->style->vertical_align.kw == VA_BASELINE) continue;
        half_leading(q->L->d, c->style, &a, &d);
        y += raise(q->L->d, c, parent_style(c, q->b), a, d);
    }
    return y;
}

static void visual_order(Lines *q, int from, int n) {
    const u8 *lv = q->in->levels + from;
    int top = 0;
    if (n > q->corder) q->order = k_realloc(q->order, (size_t)(q->corder = n * 2) * sizeof(int));
    for (int i = 0; i < n; i++) {
        q->order[i] = i;
        top = K_MAX(top, lv[i]);
    }
    for (int l = top; l > 0; l--) {
        for (int i = 0; i < n;) {
            if (lv[q->order[i]] < l) {
                i++;
                continue;
            }
            int e = i;
            while (e < n && lv[q->order[e]] >= l) e++;
            for (int a = i, z = e - 1; a < z; a++, z--) {
                int t = q->order[a];
                q->order[a] = q->order[z];
                q->order[z] = t;
            }
            i = e;
        }
    }
}

static Frag *new_frag(Inline *in, int type, Box *box) {
    Frag f;
    memset(&f, 0, sizeof(f));
    f.type = (u8)type;
    f.box = box;
    f.x = 1e9f;
    f.w = -1e9f; /* right edge until the line is finished */
    if (!in->frags) in->frags = k_alloc((size_t)(in->cfrags = K_CLAMP(in->natoms, 1, 16)) * sizeof(f)); /* most are short */
    K_PUSH(in->frags, in->nfrags, in->cfrags, f);
    return &in->frags[in->nfrags - 1];
}

static void widen(Inline *in, const int *stack, int n, float a, float z) {
    for (int i = 0; i < n; i++) {
        Frag *f = &in->frags[stack[i]];
        f->x = K_MIN(f->x, a);
        f->w = K_MAX(f->w, z);
    }
}

/* Makes the fragments of atoms [from, to) and returns the height of the line. */
static float set_line(Lines *q, Atom *v, int alt, int from, int to, float y, float l, float r, float indent, int last, int hyphen) {
    WebDoc *d = q->L->d;
    Inline *in = q->in;
    const Style *s = q->b->style;
    int n = to - from, end = trim(v, from, to), spaces = 0, gaps = 0;
    if (n > q->cax) {
        q->cax = n * 2;
        q->ax = k_realloc(q->ax, (size_t)q->cax * sizeof(float));
        q->aw = k_realloc(q->aw, (size_t)q->cax * sizeof(float));
    }

    /* widths, and how high the line is */
    float width = 0, asc = q->ascent, desc = q->descent, tall = 0;
    int last_tab = from - 1;
    for (int i = 0; i < q->nopen; i++) {
        float a, b, lead = half_leading(d, q->open[i]->style, &a, &b), sh = shift_of(q, i + 1);
        grow(a + lead + sh, b + lead - sh, &asc, &desc);
    }
    for (int i = from; i < to; i++) {
        Atom *a = &v[i];
        float adv = a->adv;
        if (a->type == ATOM_OPEN) {
            float up, down, lead = half_leading(d, a->box->style, &up, &down);
            K_PUSH(q->open, q->nopen, q->copen, a->box);
            float sh = shift_of(q, q->nopen);
            if (a->box->first) grow(up + lead + sh, down + lead - sh, &asc, &desc);
        } else if (a->type == ATOM_CLOSE) {
            if (q->nopen) q->nopen--;
        } else if (a->type == ATOM_OBJECT) {
            float up, down;
            object_extent(a->box, &up, &down);
            int kw = a->box->style->vertical_align.kw;
            if (kw == VA_TOP || kw == VA_BOTTOM) {
                tall = K_MAX(tall, up + down);
            } else {
                float sh = shift_of(q, q->nopen) + raise(d, a->box, parent_style(a->box, q->b), up, down);
                grow(up + sh, down - sh, &asc, &desc);
            }
        } else if (a->type == ATOM_TAB) {
            adv = tab_width(s, v, i, to, width + indent, s->font_size * 0.25f);
            last_tab = i;
            spaces = gaps = 0;
        } else if (a->type != ATOM_GLYPH) {
            adv = i == hyphen - 1 ? a->adv : 0;
        }
        if (i >= end && a->type == ATOM_GLYPH) adv = 0;
        if (a->type == ATOM_GLYPH && i < end) {
            if (a->flags & AF_SPACE) spaces++;
            else if (a->flags & AF_CJK) gaps++;
        }
        q->aw[i - from] = adv;
        width += adv;
    }
    if (tall > asc + desc) desc = tall - asc;

    /* alignment */
    float free = r - l - indent - width, x = l;
    int align = s->text_align, rtl = in->rtl ? in->base_rtl : s->direction == DIR_RTL;
    if (last && align == TA_JUSTIFY) align = s->text_align_last == TA_AUTO ? TA_START : s->text_align_last;
    else if (last && s->text_align_last != TA_AUTO) align = s->text_align_last;
    if (align == TA_START || align == TA_MATCH_PARENT || align == TA_AUTO) align = rtl ? TA_RIGHT : TA_LEFT;
    if (align == TA_END) align = rtl ? TA_LEFT : TA_RIGHT;
    for (int i = from; i < end && align != TA_CENTER; i++)
        if (v[i].type == ATOM_OBJECT && v[i].box->type == BOX_REPLACED && v[i].box->repl->centred) align = TA_CENTER;
    float space_add = 0, cjk_add = 0;
    if (align == TA_JUSTIFY) {
        for (int i = end; gaps && i-- > from;) /* no room after the last one */
            if (v[i].type == ATOM_GLYPH) {
                if (v[i].flags & AF_CJK) gaps--;
                break;
            }
        if (free > 0 && spaces + gaps) {
            space_add = free / ((float)spaces + (float)gaps);
            cjk_add = gaps ? space_add : 0;
            for (int i = last_tab + 1; i < end; i++) {
                if (v[i].type != ATOM_GLYPH) continue;
                if (v[i].flags & AF_SPACE) q->aw[i - from] += space_add;
                else if (v[i].flags & AF_CJK && gaps-- > 0) q->aw[i - from] += cjk_add;
            }
            free = 0;
        }
        align = rtl ? TA_RIGHT : TA_LEFT;
    }
    if (rtl) x = align == TA_RIGHT ? l + free : align == TA_CENTER || align == TA_CENTER_BLOCKS ? l + free / 2 : l;
    else x = l + indent + (align == TA_RIGHT ? free : align == TA_CENTER || align == TA_CENTER_BLOCKS ? K_MAX(free, 0) / 2 : 0);

    /* positions */
    float pen = x;
    if (in->rtl && !alt) {
        visual_order(q, from, n);
        for (int i = 0; i < n; i++) {
            q->ax[q->order[i]] = pen;
            pen += q->aw[q->order[i]];
        }
    } else {
        for (int i = 0; i < n; i++) {
            q->ax[i] = pen;
            pen += q->aw[i];
        }
    }

    /* fragments: the open boxes were advanced to the end of the line above */
    Line line = {l, y, r - l, asc + desc, y + asc, in->nfrags, 0};
    int stack[WEB_MAX_NESTING], ns = 0;
    for (int i = 0; i < q->in_n && i < WEB_MAX_NESTING; i++) {
        stack[ns++] = in->nfrags;
        new_frag(in, FRAG_BOX, q->in_open[i])->first = 0;
    }
    for (int i = from; i < to;) {
        Atom *a = &v[i];
        float ax = q->ax[i - from], aw = q->aw[i - from];
        Box *c = a->box;
        if (a->type == ATOM_OPEN) {
            if (ns < WEB_MAX_NESTING) {
                stack[ns++] = in->nfrags;
                Frag *f = new_frag(in, FRAG_BOX, c);
                f->first = !c->cont;
                f->a0 = i;
                float m = c->cont ? 0 : c->margin[3];
                f->x = ax + m;
                f->w = ax + aw;
                widen(in, stack, ns - 1, ax, ax + aw);
            }
        } else if (a->type == ATOM_CLOSE) {
            if (ns) {
                Frag *f = &in->frags[stack[ns - 1]];
                f->last = !c->split;
                f->x = K_MIN(f->x, ax);
                f->w = K_MAX(f->w, ax + aw - (c->split ? 0 : c->margin[1]));
                widen(in, stack, --ns, ax, ax + aw);
            }
        } else if (a->type == ATOM_ABS) {
            if (!c->note) static_position(q, c, ax, y);
        } else if (a->type == ATOM_OBJECT) {
            Frag *f = new_frag(in, FRAG_OBJECT, c);
            float up, down, base;
            object_extent(c, &up, &down);
            int kw = c->style->vertical_align.kw;
            if (kw == VA_TOP) base = y + up;
            else if (kw == VA_BOTTOM) base = y + asc + desc - down;
            else base = y + asc - raise(d, c, parent_style(c, q->b), up, down);
            f->x = ax + c->margin[3];
            f->y = base - up + c->margin[0];
            if (c->tcy) {
                f->x = ax + (c->style->font_size - c->w) / 2;
                f->y = base - up + (up + down - c->h) / 2;
            }
            f->w = c->w;
            f->h = c->h;
            f->a0 = i;
            f->a1 = i + 1;
            widen(in, stack, ns, ax, ax + aw);
        } else if (a->type == ATOM_GLYPH || a->type == ATOM_TAB || (a->type == ATOM_SHY && aw > 0)) {
            int e = i + 1, odd = in->rtl && !alt && in->levels[i] & 1;
            if (a->type == ATOM_GLYPH)
                while (e < to && v[e].type == ATOM_GLYPH && v[e].box == c && (!in->rtl || alt || in->levels[e] == in->levels[i])) e++;
            int stop = K_MAX(K_MIN(e, end), i);
            float x1 = odd ? q->ax[e - 1 - from] : ax, x2 = odd ? ax + aw : q->ax[e - 1 - from] + q->aw[e - 1 - from];
            if (stop > i || a->type != ATOM_GLYPH) {
                Frag *f = new_frag(in, a->type == ATOM_TAB ? FRAG_LEADER : FRAG_TEXT, c);
                f->x = x1;
                f->w = x2 - x1;
                f->a0 = i;
                f->a1 = a->type == ATOM_GLYPH ? stop : e;
                f->rtl = (u8)odd;
                f->alt = (u8)alt;
                if (i > last_tab) f->space_add = space_add, f->cjk_add = cjk_add;
                if (a->type == ATOM_TAB) {
                    const CssTab *t = s->tab_stops.v;
                    for (int k = 0; k < s->tab_stops.n; k++) /* the stop this tab went to */
                        if (t[k].at > ax - l + 0.5f && t[k].align != 'b') {
                            f->leader = t[k].leader;
                            break;
                        }
                }
            }
            widen(in, stack, ns, x1, x2);
            i = e;
            continue;
        }
        i++;
    }

    /* heights, now that boxes know who holds them */
    line.f1 = in->nfrags;
    for (int i = line.f0; i < line.f1; i++) {
        Frag *f = &in->frags[i];
        float up, down, sh = 0, rx = 0, ry = 0;
        for (const Box *c = f->type == FRAG_BOX ? f->box : f->box->parent; c && c->type == BOX_INLINE; c = c->parent) {
            if (c->style->position == POS_RELATIVE) { /* takes along everything inside */
                float dx, dy;
                web_relative_offset(c, q->w, -1, &dx, &dy);
                rx += dx;
                ry += dy;
            }
            if (c->style->vertical_align.kw == VA_BASELINE) continue;
            half_leading(d, c->style, &up, &down);
            sh += raise(d, c, parent_style(c, q->b), up, down);
        }
        if (f->type == FRAG_OBJECT) {
            int kw = f->box->style->vertical_align.kw;
            if (kw != VA_TOP && kw != VA_BOTTOM) f->y -= sh;
            f->box->x = f->x;
            f->box->y = f->y;
            float dx, dy;
            web_relative_offset(f->box, q->w, -1, &dx, &dy);
            f->x = f->box->x += dx + rx;
            f->y = f->box->y += dy + ry;
            continue;
        }
        half_leading(d, f->box->style, &up, &down);
        if (f->type == FRAG_BOX) {
            const Box *c = f->box;
            if (f->w < f->x) f->x = f->w = x;
            f->w -= f->x;
            f->y = line.baseline - sh - up - c->border[0] - c->pad[0];
            f->h = up + down + web_edges(c, 1);
        } else {
            f->y = line.baseline - sh;
            f->h = up + down;
        }
        f->x += rx;
        f->y += ry;
    }
    if (!in->lines) in->lines = k_alloc((size_t)(in->clines = K_CLAMP(in->natoms / 16, 1, 16)) * sizeof(line));
    K_PUSH(in->lines, in->nlines, in->clines, line);
    q->in_n = 0;
    for (int i = 0; i < q->nopen && i < WEB_MAX_NESTING; i++) q->in_open[q->in_n++] = q->open[i];
    return line.h;
}

/* ---- pages ------------------------------------------------------------------------------------- */

static void move_line(Inline *in, int k, float dy) {
    Line *l = &in->lines[k];
    l->y += dy;
    l->baseline += dy;
    for (int i = l->f0; i < l->f1; i++) {
        in->frags[i].y += dy;
        if (in->frags[i].type == FRAG_OBJECT) in->frags[i].box->y += dy;
    }
}

/* Moves lines that would be cut by the end of a page to the next one. Returns
 * how much the block grew. */
static float paginate(Lines *q) {
    Layout *L = q->L;
    WebDoc *d = L->d;
    Inline *in = q->in;
    const Style *s = q->b->style;
    float base = q->bfc->fy + q->by, dy = 0;
    q->b->push = 0;
    int start = 0; /* first line on the current page */
    for (int i = 0; i < in->nlines; i++) {
        Line *l = &in->lines[i];
        float notes = L->notes_ok ? notes_height(d, q->b, i) : 0, fy = base + l->y + dy;
        float shift = web_avoid_break(L, fy, l->h + (notes > 0 ? notes + WEB_NOTE_GAP : 0));
        if (shift <= 0) {
            move_line(in, i, dy);
            if (notes > 0) settle_notes(d, q->b, i, web_page_of(L, fy));
            if (i && web_page_of(L, fy) != web_page_of(L, base + in->lines[i - 1].y)) start = i;
            continue;
        }
        int cut = i;
        if (in->nlines - cut < s->widows) cut = in->nlines - s->widows;
        if (s->break_inside == BRK_AVOID && start == 0) cut = 0;
        if (cut - start < s->orphans || cut < start) cut = start;
        if (cut <= start && start > 0) cut = i; /* the page starts in this paragraph: cannot be helped */
        /* lines from the cut to this one were already in place: take them along */
        float to = web_page_start(L, web_page_of(L, fy) + 1) - base;
        float from = cut == i ? l->y + dy : in->lines[cut].y;
        float by = to - from;
        if (cut == 0) q->b->push = by; /* the whole block could move, borders and all */
        for (int k = cut; k < i; k++) move_line(in, k, by);
        dy += by;
        move_line(in, i, dy);
        if (notes > 0) settle_notes(d, q->b, i, web_page_of(L, base + in->lines[i].y));
        start = cut;
    }
    return dy;
}

/* ---- the block ---------------------------------------------------------------------------------------- */

float web_layout_lines(Layout *L, Box *b, float w, Bfc *bfc, float bx, float by) {
    WebDoc *d = L->d;
    web_shape(d, b);
    Lines q;
    memset(&q, 0, sizeof(q));
    q.L = L;
    q.b = b;
    q.in = b->inl;
    q.bfc = bfc;
    q.w = w;
    q.bx = bx;
    q.by = by;
    q.x0 = web_inner_x(b);
    q.y0 = web_inner_y(b);
    Inline *in = b->inl;
    in->nlines = in->nfrags = 0;
    const Style *s = b->style;
    float a, z, y = q.y0;
    float lead = half_leading(d, s, &a, &z);
    q.ascent = a + lead;
    q.descent = z + lead;
    if (L->notes_ok) forget_notes(d, b);
    measure(L, b, in->atoms, in->natoms, w, 0);
    if (in->first_atoms) measure(L, b, in->first_atoms, in->nfirst, w, 0);

    if (!b->has_content) { /* nothing visible, but floats and anchors still need a place */
        for (int i = 0; i < in->natoms; i++) {
            if (in->atoms[i].type == ATOM_FLOAT) put_float(&q, in->atoms[i].box, y);
            else if (in->atoms[i].type == ATOM_ABS) static_position(&q, in->atoms[i].box, q.x0, y);
        }
        return 0;
    }

    float base_indent = css_px(s->text_indent.len, w);
    int fresh = 1, i = 0;                              /* fresh: starts a line after a forced break */
    int may_split = s->overflow_wrap != OW_NORMAL || s->word_break == WB_BREAK_WORD;
    while (i < in->natoms) {
        int alt = in->first_atoms && in->nlines == 0, n = alt ? in->nfirst : in->natoms;
        Atom *v = alt ? in->first_atoms : in->atoms;
        int from = alt ? 0 : i, rest = from;
        while (rest < n && (v[rest].type == ATOM_CLOSE || (v[rest].type == ATOM_OPEN && !v[rest].box->first))) rest++;
        if (rest == n && in->nlines) break;            /* only the ends of inline boxes are left */
        int indented = s->text_indent.hanging ? !(fresh && (in->nlines == 0 || s->text_indent.each))
                                              : in->nlines == 0 || (fresh && s->text_indent.each);
        float indent = indented ? base_indent : 0, l, r;
        room(&q, y, &l, &r);

        float x = indent, spaces = 0;
        int brk = -1, end = n, forced = 0, used = 0, hyphen = 0, brk_hyphen = 0;
        int late[16], nlate = 0;                       /* floats that wait for the next line */
        for (int k = from; k < n; k++) {
            Atom *t = &v[k];
            if (t->flags & AF_BREAK && k > from && used) {
                int shy = 0;
                for (int j = k - 1; j > from && v[j].type != ATOM_GLYPH && !shy; j--)
                    if (v[j].type == ATOM_SHY) shy = j + 1;
                if (!shy || x + v[shy - 1].adv <= r - l + 0.01f) brk = k, brk_hyphen = shy;
                if (x > r - l + 0.01f) { /* had to run over: stop at the first chance */
                    if (brk != k) brk = k, brk_hyphen = 0;
                    end = brk;
                    hyphen = brk_hyphen;
                    break;
                }
            }
            if (t->type == ATOM_FLOAT) {
                Box *c = t->box;
                Place p = web_place();
                p.shrink = 1;
                web_layout_box(L, c, w, &p);
                if (!used || c->w + c->margin[1] + c->margin[3] <= r - l - x) {
                    put_float(&q, c, y);
                    room(&q, y, &l, &r);
                } else if (nlate < K_COUNT(late)) {
                    late[nlate++] = k;
                }
                continue;
            }
            if (t->type == ATOM_ABS || t->type == ATOM_SHY) continue;
            if (t->type == ATOM_BREAK) {
                end = k + 1;
                forced = 1;
                break;
            }
            if (is_space(t)) {
                spaces += t->adv;
                used = 1;
                continue;
            }
            float adv = t->type == ATOM_TAB ? tab_width(s, v, k, n, x + spaces, s->font_size * 0.25f) : t->adv;
            if (x + spaces + adv > r - l + 0.01f && t->type != ATOM_CLOSE && adv > 0) {
                if (brk > from) {
                    end = brk;
                    hyphen = brk_hyphen;
                    break;
                }
                float next = web_float_next(bfc, by + y) - by; /* far down, rounding may leave it where we are */
                if (r - l < w - 0.01f && next > y) { /* try again below the floats */
                    y = next;
                    room(&q, y, &l, &r);
                    k = from - 1;
                    x = indent;
                    spaces = 0;
                    used = 0;
                    nlate = 0;
                    for (int j = from; j < n && v[j].type == ATOM_FLOAT; j++) k = j; /* already placed */
                    continue;
                }
                if (may_split && used && t->flags & AF_WORD && t->type == ATOM_GLYPH) {
                    end = k;
                    break;
                }
            }
            x += spaces + adv;
            spaces = 0;
            if (t->type != ATOM_OPEN && t->type != ATOM_CLOSE) used = 1;
        }
        /* closing tags right after a forced break belong to the line it ended */
        while (forced && end < n && v[end].type == ATOM_CLOSE) end++;
        if (end <= from) end = from + 1;
        for (int k = from; k < end && L->notes_ok; k++) {
            if (v[k].type != ATOM_ABS || !v[k].box->note) continue;
            Note note = {v[k].box, b, in->nlines, -1, 0};
            K_PUSH(d->notes, d->nnotes, d->cnotes, note);
        }
        int is_last = forced || end >= n;
        const Box *br = NULL;
        for (int k = end; k-- > from && !br;)
            if (v[k].type == ATOM_BREAK) br = v[k].box;
        y += set_line(&q, v, alt, from, end, y, l, r, indent, is_last, hyphen);
        if (br && br->style->clear) y = K_MAX(y, web_float_clear(bfc, br->style->clear) - by);
        for (int k = 0; k < nlate; k++) if (late[k] < end) put_float(&q, v[late[k]].box, y);
        fresh = forced;
        if (alt) { /* go on from the same place in the atoms of the normal style */
            if (end >= n) break;
            for (i = 0; i < in->natoms; i++)
                if (in->atoms[i].text == v[end].text && in->atoms[i].type == v[end].type && in->atoms[i].box == v[end].box) break;
        } else {
            i = end;
        }
    }
    if (L->page_h > 0 && bfc->fy >= 0) y += paginate(&q);
    k_free(q.open);
    k_free(q.ax);
    k_free(q.aw);
    k_free(q.order);
    return y - q.y0;
}
