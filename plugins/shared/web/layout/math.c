/*
 * Layout of equations, with the distances that the font gives in its MATH table
 * (those of Cambria Math when it has none). In here y grows downwards from the
 * baseline of each box; asc and desc are measured on the ink, not on the line.
 */
#include "web/layout/math.h"

#include <math.h>

#define MAX_PARTS 64

typedef struct Dist {
    const KFont *font;
    int face;
    float size, axis, rule;
} Dist;

static float dist(const Dist *k, KMathConst id) {
    static const float usual[] = { /* for a machine without such a font */
        [K_MATH_DISPLAY_OPERATOR] = 1.4f, [K_MATH_SUB_DOWN] = 0.2f, [K_MATH_SUB_TOP_MAX] = 0.35f, [K_MATH_SUB_DROP] = 0.1f, [K_MATH_SUP_UP] = 0.38f,
        [K_MATH_SUP_BOTTOM_MIN] = 0.12f, [K_MATH_SUP_DROP] = 0.25f, [K_MATH_SUB_SUP_GAP] = 0.2f, [K_MATH_SUP_BOTTOM_MAX] = 0.35f,
        [K_MATH_SCRIPT_SPACE] = 0.05f, [K_MATH_UPPER_GAP] = 0.12f, [K_MATH_UPPER_RISE] = 0.2f, [K_MATH_LOWER_GAP] = 0.12f, [K_MATH_LOWER_DROP] = 0.6f,
        [K_MATH_STACK_UP] = 0.45f, [K_MATH_STACK_UP_DISPLAY] = 0.7f, [K_MATH_STACK_DOWN] = 0.35f, [K_MATH_STACK_DOWN_DISPLAY] = 0.7f,
        [K_MATH_STACK_GAP] = 0.2f, [K_MATH_STACK_GAP_DISPLAY] = 0.35f, [K_MATH_NUM_UP] = 0.45f, [K_MATH_NUM_UP_DISPLAY] = 0.7f,
        [K_MATH_DEN_DOWN] = 0.35f, [K_MATH_DEN_DOWN_DISPLAY] = 0.7f, [K_MATH_NUM_GAP] = 0.06f, [K_MATH_NUM_GAP_DISPLAY] = 0.15f,
        [K_MATH_DEN_GAP] = 0.06f, [K_MATH_DEN_GAP_DISPLAY] = 0.15f, [K_MATH_ROOT_BEFORE] = 0.1f, [K_MATH_ROOT_AFTER] = -0.4f};
    float v = (int)id < K_COUNT(usual) ? usual[id] : 0;
    k_font_math_const(k->font, id, &v);
    return v * k->size;
}

static Dist distances(WebDoc *d, const Style *s) {
    static const char *const family[] = {"Cambria Math", "Cambria"};
    Dist k = {NULL, web_face_for(d, s, NULL, 0x221A, -1), s->font_size, 0, 0};
    float v;
    if (!k_font_math_const(d->faces[k.face]->font, K_MATH_AXIS, &v)) {
        Style other = *s;
        other.font_family.v = family;
        other.font_family.n = 2;
        other.font_italic = 0;
        other.font_weight = 400;
        k.face = web_face_for(d, &other, NULL, 0x221A, -1);
    }
    k.font = d->faces[k.face]->font;
    k.axis = dist(&k, K_MATH_AXIS);
    k.rule = dist(&k, K_MATH_FRACTION_RULE);
    if (k.axis <= 0) k.axis = 0.25f * k.size;
    if (k.rule <= 0) k.rule = 0.06f * k.size;
    return k;
}

static MathPiece *piece(WebDoc *d, MathBox *m, int kind) {
    if (m->n == m->cap && m->cap < MAX_PARTS) {
        MathPiece *more = k_arena_alloc(&d->arena, (size_t)(m->cap = m->cap ? m->cap * 4 : 4) * sizeof(*more));
        if (m->n) memcpy(more, m->v, (size_t)m->n * sizeof(*more));
        m->v = more;
    }
    MathPiece *p = &m->v[m->n < MAX_PARTS ? m->n++ : MAX_PARTS - 1];
    memset(p, 0, sizeof(*p));
    p->kind = (u8)kind;
    return p;
}

static void bar(WebDoc *d, MathBox *m, float x, float y, float w, float h) {
    MathPiece *p = piece(d, m, PIECE_BAR);
    p->x = x, p->y = y, p->w = w, p->h = h;
}

static void frame(WebDoc *d, MathBox *m, float y, float w, float h, float t) {
    bar(d, m, 0, y, w, t);
    bar(d, m, 0, y + h - t, w, t);
    bar(d, m, 0, y, t, h);
    bar(d, m, w - t, y, t, h);
}

static void line(WebDoc *d, MathBox *m, int kind, float x, float y, float w, float h, float t) {
    MathPiece *p = piece(d, m, kind);
    p->x = x, p->y = y, p->w = w, p->h = h;
    p->line = t;
}

static int empty(const Box *b) { return !b || (b->math->kind == MATH_ROW && !b->first); }

/* Puts a child at x and its baseline at y. */
static void put(Box *c, float x, float y) {
    c->x = x;
    c->y = y - c->math->asc;
}

/* Ends a box: from places around the baseline to places from its corner. */
static void finish(Box *b, float w, float asc, float desc) {
    b->math->asc = asc;
    b->math->desc = desc;
    b->w = K_MAX(w, 0);
    b->h = K_MAX(asc + desc, 0);
    for (Box *c = b->first; c; c = c->next) c->y += asc;
}

static void cover(const Box *c, float y, float *asc, float *desc) {
    *asc = K_MAX(*asc, c->math->asc - y);
    *desc = K_MAX(*desc, c->math->desc + y);
}

/* dir="rtl": the same, from the other side. */
static void mirror(Box *b) {
    MathBox *m = b->math;
    if (b->style->direction != DIR_RTL || m->kind == MATH_TOKEN) return;
    for (Box *c = b->first; c; c = c->next) c->x = b->w - c->x - c->w;
    for (int i = 0; i < m->n; i++) {
        MathPiece *v = &m->v[i];
        v->flip = v->kind == PIECE_GLYPH;
        v->x = b->w - v->x - (v->kind == PIECE_BAR || v->kind == PIECE_ELLIPSE ? v->w : 0);
        if (v->kind == PIECE_LINE) v->w = -v->w;
    }
}

/* ---- tokens ------------------------------------------------------------------------- */

static const Atom *only_glyph(const Box *b) {
    const Inline *in = b->first ? b->first->inl : NULL;
    const Atom *a = NULL;
    for (int i = 0; in && i < in->natoms; i++) {
        if (in->atoms[i].type != ATOM_GLYPH || in->atoms[i].flags & AF_SPACE) continue;
        if (a) return NULL;
        a = &in->atoms[i];
    }
    return a;
}

/* The pieces take the place of the letters, which are not seen but are still
 * what is selected and searched. */
static void replace(Box *b, float w, float asc, float desc) {
    Box *t = b->first;
    b->math->stretched = 1;
    b->math->asc = asc;
    b->math->desc = desc;
    b->w = w;
    b->h = asc + desc;
    t->x = 0;
    t->y = asc - web_box_baseline(t, 0);
}

/* A glyph as large as asked, in one or several parts. */
static int enlarge(Layout *L, Box *b, int face, int glyph, int upright, float want, float middle) {
    WebDoc *d = L->d;
    MathBox *m = b->math;
    const KFont *f = d->faces[face]->font;
    KMathPart part[MAX_PARTS - 4];
    float size = b->style->font_size, wide = 0, high = size, across = size, got = 0, box[4];
    int n = k_font_math_size(f, glyph, upright, want / size, part, K_COUNT(part), &got);
    if (!n) {
        if (!k_font_bounds(f, glyph, box)) return 0;
        float has = (upright ? box[3] - box[1] : box[2] - box[0]) * size;
        if (has <= 0 || has >= want) return 0;
        has = K_MIN(want / has, 40); /* no larger ones: the same, pulled */
        if (upright) high *= has, across *= K_MIN(has, 1.3f);
        else across *= has;
        part[0] = (KMathPart){glyph, 0};
        n = 1;
    }
    float lo = 1e9f, hi = -1e9f;
    m->n = 0;
    for (int i = 0; i < n; i++) {
        MathPiece *p = piece(d, m, PIECE_GLYPH);
        p->face = (u16)face;
        p->glyph = (u32)part[i].glyph;
        p->w = across;
        p->h = high;
        if (!k_font_bounds(f, part[i].glyph, box)) continue;
        if (upright) {
            p->y = -(part[i].at - (n > 1 ? box[1] : 0)) * high;
            lo = K_MIN(lo, -p->y + box[1] * high);
            hi = K_MAX(hi, -p->y + box[3] * high);
            wide = K_MAX(wide, k_font_advance(f, part[i].glyph) * across);
        } else {
            p->x = (part[i].at - box[0]) * across;
            lo = K_MIN(lo, box[1] * high);
            hi = K_MAX(hi, box[3] * high);
            wide = K_MAX(wide, p->x + box[2] * across);
        }
    }
    if (lo > hi) return m->n = 0;
    float move = upright ? middle - (lo + hi) / 2 : 0; /* around the axis */
    for (int i = 0; i < n; i++) m->v[i].y -= move;
    m->italic = n == 1 ? k_font_math_italic(f, part[0].glyph) * size : 0;
    replace(b, wide, hi + move, -(lo + move));
    return 1;
}

static void token(Layout *L, Box *b, const Dist *k) {
    MathBox *m = b->math;
    Box *t = b->first;
    Place p = web_place();
    p.shrink = 1;
    web_layout_box(L, t, 1e5f, &p);
    float base = web_box_baseline(t, 0), asc = -1e9f, desc = -1e9f, w = t->w;
    const Inline *in = t->inl;
    m->n = m->stretched = 0;
    m->italic = m->lean = 0;
    t->x = 0;
    for (int i = 0; in && i < in->natoms; i++) {
        const Atom *a = &in->atoms[i];
        float box[4];
        if (a->type == ATOM_OBJECT) asc = K_MAX(asc, base), desc = K_MAX(desc, t->h - base);
        if (a->type != ATOM_GLYPH || a->flags & AF_SPACE) continue;
        const KFont *f = L->d->faces[a->face]->font;
        if (!k_font_bounds(f, (int)GLYPH_ID(a->glyph), box)) continue;
        asc = K_MAX(asc, box[3] * b->style->font_size);
        desc = K_MAX(desc, -box[1] * b->style->font_size);
        m->italic = k_font_math_italic(f, (int)GLYPH_ID(a->glyph)) * b->style->font_size;
        float at;
        if (in->natoms == 1 && k_font_math_accent(f, (int)GLYPH_ID(a->glyph), &at)) m->lean = at * b->style->font_size - t->w / 2;
        if (in->natoms == 1 && a->adv <= 0) { /* a mark that expects a letter before it */
            w = (box[2] - box[0]) * b->style->font_size;
            t->x = -box[0] * b->style->font_size;
            m->lean = 0;
        }
    }
    if (asc < -1e8f) asc = desc = 0;
    if (!m->op) asc = K_MAX(asc, 0), desc = K_MAX(desc, 0);
    t->y = -K_MAX(base, 0);
    finish(b, w, asc, desc);
    const Atom *a = m->op & MO_LARGE && m->display ? only_glyph(b) : NULL;
    if (!a) return;
    float want = dist(k, K_MATH_DISPLAY_OPERATOR);
    enlarge(L, b, a->face, (int)GLYPH_ID(a->glyph), 1, K_MAX(want, (asc + desc) * 1.4f), k->axis);
}

static int stretches(const Box *o, int sideways) {
    return o && o->math->op & MO_STRETCHY && !(o->math->op & MO_SIDEWAYS) == !sideways;
}

static void stretch_up(Layout *L, Box *o, const Dist *k, float asc, float desc) {
    const Atom *a = only_glyph(o);
    MathBox *m = o->math;
    float middle = k->axis, want = m->op & MO_SYMMETRIC ? 2 * K_MAX(asc - middle, desc + middle) : asc + desc;
    if (!(m->op & MO_SYMMETRIC)) middle = (asc - desc) / 2;
    if (m->max_size > 0) want = K_MIN(want, m->max_size);
    if (m->min_size > 0) want = K_MAX(want, m->min_size);
    if (!a || want <= (m->asc + m->desc) * 1.02f) return;
    enlarge(L, o, a->face, (int)GLYPH_ID(a->glyph), 1, want * 0.95f, middle);
}

/* ---- rows ----------------------------------------------------------------------------- */

static void layout(Layout *L, Box *b);

static void children(Layout *L, Box *b) {
    for (Box *c = b->first; c; c = c->next) layout(L, c);
}

/* A box whose operator changed size is put together again around it. */
static void again(Layout *L, Box *b);

static void row(Layout *L, Box *b, const Dist *k) {
    float asc = 0, desc = 0, x = 0;
    int any = 0, rest = 0;
    for (Box *c = b->first; c; c = c->next) {
        if (stretches(web_math_core(c), 0)) {
            any = 1;
            continue;
        }
        if (!rest++) asc = c->math->asc, desc = c->math->desc;
        else cover(c, 0, &asc, &desc);
    }
    for (Box *c = b->first; c && any; c = c->next) {
        Box *o = web_math_core(c);
        if (!stretches(o, 0) || (!rest && o->math->min_size <= 0)) continue;
        stretch_up(L, o, k, asc, desc);
        if (o != c) again(L, c);
    }
    asc = desc = 0;
    for (Box *c = b->first; c; c = c->next) {
        Box *o = web_math_core(c);
        if (o) x += o->math->lspace;
        put(c, x, 0);
        x += c->w;
        if (o) x += o->math->rspace;
        if (c == b->first) asc = c->math->asc, desc = c->math->desc;
        else cover(c, 0, &asc, &desc);
    }
    b->math->italic = b->first && b->first == b->last ? b->first->math->italic : 0;
    b->math->lean = b->first && b->first == b->last ? b->first->math->lean : 0;
    finish(b, x, asc, desc);
}

/* ---- fractions and roots ------------------------------------------------------------------ */

static float aligned(int align, float room) { return align == TA_LEFT ? 0 : align == TA_RIGHT ? room : room / 2; }

static void fraction(Layout *L, Box *b, const Dist *k) {
    MathBox *m = b->math;
    Box *num = b->first, *den = num->next;
    int show = m->display;
    float t = m->rule >= 0 ? m->rule : -m->rule * k->rule, side = 0.1f * k->size, w = K_MAX(num->w, den->w), up, down;
    m->n = 0;
    if (t > 0) {
        up = K_MAX(dist(k, show ? K_MATH_NUM_UP_DISPLAY : K_MATH_NUM_UP), k->axis + t / 2 + dist(k, show ? K_MATH_NUM_GAP_DISPLAY : K_MATH_NUM_GAP) + num->math->desc);
        down = K_MAX(dist(k, show ? K_MATH_DEN_DOWN_DISPLAY : K_MATH_DEN_DOWN), -k->axis + t / 2 + dist(k, show ? K_MATH_DEN_GAP_DISPLAY : K_MATH_DEN_GAP) + den->math->asc);
        bar(L->d, m, side, -k->axis - t / 2, w, t);
    } else {
        up = dist(k, show ? K_MATH_STACK_UP_DISPLAY : K_MATH_STACK_UP);
        down = dist(k, show ? K_MATH_STACK_DOWN_DISPLAY : K_MATH_STACK_DOWN);
        float gap = up - num->math->desc + down - den->math->asc, least = dist(k, show ? K_MATH_STACK_GAP_DISPLAY : K_MATH_STACK_GAP);
        if (gap < least) up += (least - gap) / 2, down += (least - gap) / 2;
    }
    put(num, side + aligned(m->align[0], w - num->w), -up);
    put(den, side + aligned(m->align[1], w - den->w), down);
    finish(b, w + 2 * side, up + num->math->asc, down + den->math->desc);
}

static void root(Layout *L, Box *b, const Dist *k) {
    MathBox *m = b->math;
    Box *in = b->first, *index = in->next;
    float gap = dist(k, m->display ? K_MATH_ROOT_GAP_DISPLAY : K_MATH_ROOT_GAP), t = dist(k, K_MATH_ROOT_RULE), got = 0, box[4] = {0, 0, 0.6f, 1};
    float asc = K_MAX(in->math->asc, 0.45f * k->size), desc = K_MAX(in->math->desc, 0);
    if (t <= 0) t = k->rule;
    if (gap <= 0) gap = 2 * t;
    int glyph = k_font_glyph(k->font, 0x221A), n;
    KMathPart part[MAX_PARTS - 4];
    float want = asc + desc + gap + t, size = k->size;
    m->n = 0;
    n = k_font_math_size(k->font, glyph, 1, want / size, part, K_COUNT(part), &got);
    if (!n) {
        k_font_bounds(k->font, glyph, box);
        size = K_MAX(size, want / K_MAX(box[3] - box[1], 0.1f));
        part[n++] = (KMathPart){glyph, 0};
    }
    float lo = 1e9f, hi = -1e9f, wide = 0;
    for (int i = 0; i < n; i++) {
        MathPiece *p = piece(L->d, m, PIECE_GLYPH);
        p->face = (u16)k->face;
        p->glyph = (u32)part[i].glyph;
        p->w = p->h = size;
        if (!k_font_bounds(k->font, part[i].glyph, box)) continue;
        p->y = -(part[i].at - (n > 1 ? box[1] : 0)) * size;
        lo = K_MIN(lo, -p->y + box[1] * size);
        hi = K_MAX(hi, -p->y + box[3] * size);
        wide = K_MAX(wide, k_font_advance(k->font, part[i].glyph) * size);
    }
    if (hi - lo > want) gap += (hi - lo - want) / 2; /* the room left goes to both sides */
    float top = asc + gap + t, x = 0, over = 0;
    if (index && !empty(index)) {
        float raise = 0.6f;
        k_font_math_const(k->font, K_MATH_ROOT_RAISE, &raise);
        float up = raise * (hi - lo) - (hi - lo - top) + index->math->desc;
        put(index, K_MAX(dist(k, K_MATH_ROOT_BEFORE), 0), -up);
        x = K_MAX(index->x + index->w + dist(k, K_MATH_ROOT_AFTER), 0);
        over = K_MAX(up + index->math->asc - top, 0);
    } else if (index) {
        put(index, 0, 0);
    }
    for (int i = 0; i < n; i++) m->v[i].x = x, m->v[i].y += hi - top;
    bar(L->d, m, x + wide - 0.5f, -top, in->w + 0.5f + 0.05f * k->size, t);
    put(in, x + wide, 0);
    finish(b, x + wide + in->w + 0.05f * k->size, top + over + dist(k, K_MATH_ROOT_EXTRA), K_MAX(hi - lo - top, desc));
}

/* ---- scripts and limits ---------------------------------------------------------------------- */

static void scripts(Box *b, const Dist *k) {
    Box *base = b->first;
    const Box *o = web_math_core(base);
    int simple = base->math->kind == MATH_TOKEN && !base->math->stretched;
    float up = 0, down = 0, asc = base->math->asc, desc = base->math->desc, x = 0, after = dist(k, K_MATH_SCRIPT_SPACE), pre = 0;
    int i = 0, subs = 0, sups = 0;
    for (Box *c = base->next; c; c = c->next, i++) {
        if (empty(c)) continue;
        if (i & 1) {
            up = K_MAX(up, K_MAX(dist(k, K_MATH_SUP_UP), dist(k, K_MATH_SUP_BOTTOM_MIN) + c->math->desc));
            if (!simple) up = K_MAX(up, base->math->asc - dist(k, K_MATH_SUP_DROP));
            sups = 1;
        } else {
            down = K_MAX(down, K_MAX(dist(k, K_MATH_SUB_DOWN), c->math->asc - dist(k, K_MATH_SUB_TOP_MAX)));
            if (!simple) down = K_MAX(down, base->math->desc + dist(k, K_MATH_SUB_DROP));
            subs = 1;
        }
    }
    for (Box *c = base->next; c && c->next && subs && sups; c = c->next->next) { /* not into each other */
        if (empty(c) || empty(c->next)) continue;
        float gap = up - c->next->math->desc + down - c->math->asc, least = dist(k, K_MATH_SUB_SUP_GAP);
        if (gap >= least) continue;
        float room = K_CLAMP(dist(k, K_MATH_SUP_BOTTOM_MAX) - (up - c->next->math->desc), 0, least - gap);
        up += room;
        down += least - gap - room;
    }
    i = 0;
    for (Box *c = base->next; c && c->next; c = c->next->next, i += 2)
        if (i >= b->math->pre) pre += K_MAX(c->w, c->next->w) + after;
    float front = 0;
    put(base, pre, 0);
    x = pre + base->w;
    i = 0;
    float lean = base->math->italic;
    int large = o && o->math->op & MO_LARGE;
    for (Box *c = base->next; c && c->next; c = c->next->next, i += 2) {
        Box *sup = c->next;
        float w = K_MAX(c->w, sup->w);
        if (i < b->math->pre) {
            put(c, x - (large && lean > 0 ? lean : 0), down);
            put(sup, x + (large ? 0 : lean), -up);
            x = K_MAX(c->x + c->w, sup->x + sup->w) + after;
            lean = 0;
            large = 0;
        } else {
            put(c, front + w - c->w, down);
            put(sup, front + w - sup->w, -up);
            front += w + after;
        }
        if (!empty(c)) cover(c, down, &asc, &desc);
        if (!empty(sup)) cover(sup, -up, &asc, &desc);
    }
    finish(b, x, asc, desc);
}

static void stretch_along(Layout *L, Box *c, float w) {
    Box *o = web_math_core(c);
    const Atom *a = stretches(o, 1) ? only_glyph(o) : NULL;
    if (!a || o->w >= w * 0.98f) return;
    int glyph = (int)GLYPH_ID(a->glyph), face = a->face;
    u32 cp = o->math->cp, wide = cp == '^' || cp == 0x2C6 ? 0x302 : cp == '~' || cp == 0x2DC ? 0x303 : cp == 0x2C7 ? 0x30C : 0;
    if (cp == '_' || cp == 0xAF || cp == 0x2C9 || cp == 0x2CD || cp == 0x203E || cp == 0x304 || cp == 0x305 || cp == 0x332) {
        float t = distances(L->d, o->style).rule;
        o->math->n = 0;
        bar(L->d, o->math, 0, -t, w, t);
        replace(o, w, t, 0);
    } else {
        int other = wide ? k_font_glyph(L->d->faces[face]->font, wide) : 0; /* the accent that comes in several widths */
        if (!enlarge(L, o, face, other ? other : glyph, 0, w, 0)) return;
    }
    if (o != c) again(L, c);
}

static void limits(Layout *L, Box *b, const Dist *k) {
    MathBox *m = b->math;
    Box *base = b->first, *under = base->next, *over = under->next;
    Box *o = web_math_core(base);
    if (o && o->math->op & MO_MOVABLE && !m->display) { /* beside it, when the line has no room */
        m->pre = 2;
        scripts(b, k);
        return;
    }
    float w = base->w, asc = base->math->asc, desc = base->math->desc;
    int large = o && o->math->op & MO_LARGE;
    stretch_along(L, under, w);
    stretch_along(L, over, w);
    w = K_MAX(w, K_MAX(under->w, over->w));
    if (stretches(o, 1)) { /* an arrow under a text */
        stretch_along(L, base, w);
        w = K_MAX(w, base->w);
        asc = base->math->asc, desc = base->math->desc;
    }
    float lean = large ? base->math->italic / 2 : 0;
    put(base, (w - base->w) / 2, 0);
    put(under, 0, 0);
    put(over, 0, 0);
    if (!empty(under)) {
        float gap = m->under_accent ? 0.08f * k->size : dist(k, K_MATH_LOWER_GAP), y = desc + gap + under->math->asc;
        if (!m->under_accent) y = K_MAX(y, large ? desc + dist(k, K_MATH_LOWER_DROP) : 0);
        put(under, (w - under->w) / 2 - lean, y);
        desc = y + under->math->desc;
    }
    if (!empty(over)) {
        float gap = m->accent ? 0.08f * k->size : dist(k, K_MATH_UPPER_GAP), y = asc + gap + over->math->desc;
        if (!m->accent) y = K_MAX(y, large ? asc + dist(k, K_MATH_UPPER_RISE) : 0);
        put(over, (w - over->w) / 2 + (m->accent ? base->math->lean : lean), -y);
        asc = y + over->math->asc;
    }
    finish(b, w, asc, desc);
}

/* ---- tables --------------------------------------------------------------------------------------- */

/* Word `i` of a list; the last one serves for the rest. */
static const char *word_of(const char *s, int i, size_t *n) {
    const char *last = NULL;
    *n = 0;
    while (s && *s) {
        s += strspn(s, " \t\n");
        size_t k = strcspn(s, " \t\n");
        if (!k) break;
        last = s;
        *n = k;
        if (!i--) break;
        s += k;
    }
    return last;
}

/* The column of each cell, past those that come down from the rows above. */
static int columns(Box *b) {
    int below[101], cols = 0;
    memset(below, 0, sizeof(below));
    for (Box *q = b->first; q; q = q->next) {
        int i = 0;
        for (Box *c = q->first; c; c = c->next) {
            while (i < 100 && below[i]) i++;
            c->math->col = K_MIN(i, 99);
            c->math->span = K_CLAMP(c->math->span, 1, 100 - c->math->col);
            for (int j = 0; j < c->math->span; j++) below[c->math->col + j] = K_MAX(c->math->rows, 1);
            i = c->math->col + c->math->span;
            cols = K_MAX(cols, i);
        }
        for (int j = 0; j < 100; j++) below[j] -= below[j] > 0;
    }
    return cols;
}

static int ruled(const char *list, int i) {
    size_t n;
    const char *s = word_of(list, i, &n);
    return s && n > 4 && (!strncmp(s, "solid", 5) || !strncmp(s, "dashed", 6));
}

static void matrix(Layout *L, Box *b, const Dist *k) {
    float col[101], h = 0, em = k->size;
    int cols = columns(b), r = 0;
    memset(col, 0, sizeof(col));
    MathBox *m = b->math;
    m->n = 0;
    for (int spans = 0; spans < 2; spans++)
        for (Box *q = b->first; q; q = q->next)
            for (Box *c = q->first; c; c = c->next) {
                int i = c->math->col, span = c->math->span;
                float has = 0;
                if ((span > 1) != spans) continue;
                for (int j = i; j < i + span; j++) has += col[j];
                if (c->w > has) col[i + span - 1] += c->w - has;
            }
    size_t n;
    float gap = K_MAX(web_math_length(m->size[0], em, 0.8f * em), 0), x[102], lead = K_MAX(web_math_length(m->size[1], em, 0.5f * em), 0);
    int framed = m->notation && strcmp(m->notation, "none");
    x[0] = framed ? 0.4f * em : 0;
    for (int i = 0; i < cols; i++) x[i + 1] = x[i] + col[i] + gap;
    float w = cols ? x[cols] - gap + (framed ? 0.4f * em : 0) : 0;
    if (framed) h = 0.4f * em;
    for (Box *q = b->first; q; q = q->next, r++) {
        float asc = 0.6f * em, desc = 0.2f * em;
        for (Box *c = q->first; c; c = c->next)
            if (c->math->rows <= 1) cover(c, 0, &asc, &desc);
        for (Box *c = q->first; c; c = c->next) {
            int i = c->math->col;
            const char *al = word_of(c->math->columns, 0, &n);
            if (!al) al = word_of(q->math->columns, i, &n);
            if (!al) al = word_of(m->columns, i, &n);
            int to = al && !strncmp(al, "left", 4) ? TA_LEFT : al && !strncmp(al, "right", 5) ? TA_RIGHT : TA_CENTER;
            put(c, x[i] + aligned(to, x[i + c->math->span] - gap - x[i] - c->w), 0);
        }
        finish(q, w, asc, desc);
        mirror(q);
        q->x = 0;
        q->y = h;
        h += asc + desc + (q->next ? lead : 0);
        if (q->next && ruled(m->row_lines, r)) bar(L->d, m, 0, h - lead / 2 - k->rule / 2, w, k->rule);
    }
    for (Box *q = b->first; q; q = q->next) /* the middle of the rows it takes */
        for (Box *c = q->first; c; c = c->next) {
            const Box *end = q;
            for (int i = 1; i < c->math->rows && end->next; i++) end = end->next;
            if (c->math->rows > 1) c->y = (end->y + end->h - q->y - c->h) / 2;
        }
    if (framed) h += 0.4f * em;
    for (int i = 0; i + 1 < cols; i++)
        if (ruled(m->lines, i)) bar(L->d, m, x[i + 1] - gap / 2 - k->rule / 2, 0, k->rule, h);
    if (framed) frame(L->d, m, 0, w, h, k->rule);
    float asc = h / 2 + k->axis;
    for (int i = 0; i < m->n; i++) m->v[i].y -= asc;
    for (Box *q = b->first; q; q = q->next) q->y -= asc;
    finish(b, w, asc, h - asc);
}

/* ---- the rest ---------------------------------------------------------------------------------------- */

/* mpadded: "2em", "+1ex", "150%", "50%height" */
static float padded(const char *s, float own, const float dim[3], float em, int is_shift) {
    const char *e, *start;
    if (!s) return own;
    s += strspn(s, " ");
    int sign = *s == '+' ? 1 : *s == '-' ? -1 : 0;
    start = s += sign != 0;
    float v = (float)k_strtod(s, &e);
    if (e == s) return web_math_length(s, em, own);
    int part = *e == '%';
    if (part) v /= 100, e++;
    e += strspn(e, " ");
    if (!strncmp(e, "width", 5)) v *= dim[0];
    else if (!strncmp(e, "height", 6)) v *= dim[1];
    else if (!strncmp(e, "depth", 5)) v *= dim[2];
    else if (part || !*e) v *= own;
    else v = web_math_length(start, em, own);
    v = K_CLAMP(v, -1e4f, 1e4f);
    return sign ? (is_shift ? 0 : own) + (float)sign * v : v;
}

static void pad(Box *b, const Dist *k) {
    MathBox *m = b->math;
    float dim[3] = {b->w, m->asc, m->desc}, em = k->size;
    float w = padded(m->size[0], dim[0], dim, em, 0), asc = padded(m->size[1], dim[1], dim, em, 0), desc = padded(m->size[2], dim[2], dim, em, 0);
    float dx = padded(m->size[3], 0, dim, em, 1), dy = padded(m->size[4], 0, dim, em, 1);
    for (Box *c = b->first; c; c = c->next) c->x += dx, c->y -= dim[1] + dy;
    finish(b, w, asc, desc);
    if (m->kind == MATH_SPACE) b->w = w; /* may take room away */
}

static int has_word(const char *list, const char *w) {
    size_t n = strlen(w);
    for (const char *s = strstr(list, w); s; s = strstr(s + 1, w))
        if ((s == list || s[-1] == ' ') && (!s[n] || s[n] == ' ')) return 1;
    return 0;
}

static void enclose(Layout *L, Box *b, const Dist *k) {
    MathBox *m = b->math;
    Box *in = b->first;
    const char *v = m->notation;
    WebDoc *d = L->d;
    float g = 0.3f * k->size, t = k->rule, asc = in->math->asc + g, desc = in->math->desc + g, w = in->w + 2 * g, h = asc + desc;
    int box = has_word(v, "box") || has_word(v, "roundedbox"), division = has_word(v, "longdiv");
    m->n = 0;
    if (has_word(v, "circle")) {
        float grow = 0.2f;
        asc += h * grow, desc += h * grow, g += w * grow, w *= 1 + 2 * grow, h *= 1 + 2 * grow;
        line(d, m, PIECE_ELLIPSE, 0, -asc, w, h, t);
    }
    if (box || division || has_word(v, "top") || has_word(v, "actuarial")) bar(d, m, 0, -asc, w, t);
    if (box || has_word(v, "bottom") || has_word(v, "madruwb")) bar(d, m, 0, desc - t, w, t);
    if (box || division || has_word(v, "left")) bar(d, m, 0, -asc, t, h);
    if (box || has_word(v, "right") || has_word(v, "actuarial") || has_word(v, "madruwb")) bar(d, m, w - t, -asc, t, h);
    if (has_word(v, "updiagonalstrike")) line(d, m, PIECE_LINE, 0, desc, w, -h, t);
    if (has_word(v, "downdiagonalstrike")) line(d, m, PIECE_LINE, 0, -asc, w, h, t);
    if (has_word(v, "horizontalstrike")) bar(d, m, 0, (desc - asc - t) / 2, w, t);
    if (has_word(v, "verticalstrike")) bar(d, m, (w - t) / 2, -asc, t, h);
    put(in, g, 0);
    finish(b, w, asc, desc);
}

static void arrange(Layout *L, Box *b, const Dist *k) {
    switch (b->math->kind) {
    case MATH_TOKEN: token(L, b, k); break;
    case MATH_FRAC: fraction(L, b, k); break;
    case MATH_ROOT: root(L, b, k); break;
    case MATH_SCRIPTS: scripts(b, k); break;
    case MATH_LIMITS: limits(L, b, k); break;
    case MATH_TABLE: matrix(L, b, k); break;
    case MATH_ENCLOSE: enclose(L, b, k); break;
    case MATH_TABLE_ROW: break;
    case MATH_SPACE: case MATH_PADDED:
        row(L, b, k);
        pad(b, k);
        break;
    default: row(L, b, k);
    }
    mirror(b);
}

static void again(Layout *L, Box *b) {
    Dist k = distances(L->d, b->style);
    if (b->math->kind != MATH_TOKEN) {
        if (b->math->kind == MATH_ROW && b->first) again(L, b->first);
        arrange(L, b, &k);
    }
}

static void layout(Layout *L, Box *b) {
    if (++L->budget > 4000000) return;
    web_resolve_edges(b, 0);
    if (b->math->kind != MATH_TOKEN) children(L, b);
    Dist k = distances(L->d, b->style);
    arrange(L, b, &k);
}

void web_layout_math(Layout *L, Box *b) {
    if (b->math->done) return; /* nothing around it changes its size */
    b->math->done = 1;
    layout(L, b);
}
