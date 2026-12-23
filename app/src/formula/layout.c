/*
 * From the tree of a formula to glyphs and bars. Each function lays out one node
 * at the origin, with its marks at the end of the list, and whoever asked for it
 * moves them. y grows downwards from the baseline; asc and desc are measured on
 * the ink.
 */
#include "formula/formula.h"
#include "formula/tex.h"

#include <math.h>

#define MAX_MARKS 8000
#define PARTS 48

typedef struct Out {
    Formula *f;
    const KFont *font;
    float size;
} Out;

typedef struct Box {
    float w, asc, desc;
    float italic;     /* how much the last glyph leans out */
    float lean;       /* where its accent goes, from the middle */
    int from, to;     /* its marks */
    int simple;       /* one glyph of the usual size */
    int large;        /* a large operator */
} Box;

static Box layout(Out *o, const TexNode *n, int style);

/* ---- the font ---- */

static const KFont *face(void) {
    static const KFont *f;
    if (!f) f = k_sysfont("Cambria Math", 400, 0);
    if (!f) f = k_sysfont("Cambria", 400, 0);
    if (!f) f = k_sysfont("serif", 400, 0);
    if (!f) f = k_sysfont_for_char('x', 400, 0);
    return f;
}

static float size_at(const Out *o, int style) {
    float v = 0.73f;
    if (style <= ST_TEXT) return o->size;
    if (style == ST_TINY) v = 0.6f;
    k_font_math_const(o->font, style == ST_SCRIPT ? K_MATH_SCRIPT_SCALE : K_MATH_SCRIPT_SCRIPT_SCALE, &v);
    return o->size * K_CLAMP(v, 0.5f, 0.9f);
}

static float dist(const Out *o, KMathConst id, float size) {
    static const float usual[] = { /* for a machine without such a font */
        [K_MATH_DISPLAY_OPERATOR] = 1.4f, [K_MATH_AXIS] = 0.25f, [K_MATH_SUB_DOWN] = 0.2f, [K_MATH_SUB_TOP_MAX] = 0.35f, [K_MATH_SUB_DROP] = 0.1f, [K_MATH_SUP_UP] = 0.38f,
        [K_MATH_SUP_BOTTOM_MIN] = 0.12f, [K_MATH_SUP_DROP] = 0.25f, [K_MATH_SUB_SUP_GAP] = 0.2f, [K_MATH_SUP_BOTTOM_MAX] = 0.35f,
        [K_MATH_SCRIPT_SPACE] = 0.05f, [K_MATH_UPPER_GAP] = 0.12f, [K_MATH_UPPER_RISE] = 0.2f, [K_MATH_LOWER_GAP] = 0.12f, [K_MATH_LOWER_DROP] = 0.6f,
        [K_MATH_STACK_UP] = 0.45f, [K_MATH_STACK_UP_DISPLAY] = 0.7f, [K_MATH_STACK_DOWN] = 0.35f, [K_MATH_STACK_DOWN_DISPLAY] = 0.7f,
        [K_MATH_STACK_GAP] = 0.2f, [K_MATH_STACK_GAP_DISPLAY] = 0.35f, [K_MATH_NUM_UP] = 0.45f, [K_MATH_NUM_UP_DISPLAY] = 0.7f,
        [K_MATH_DEN_DOWN] = 0.35f, [K_MATH_DEN_DOWN_DISPLAY] = 0.7f, [K_MATH_NUM_GAP] = 0.06f, [K_MATH_NUM_GAP_DISPLAY] = 0.15f, [K_MATH_FRACTION_RULE] = 0.06f,
        [K_MATH_DEN_GAP] = 0.06f, [K_MATH_DEN_GAP_DISPLAY] = 0.15f, [K_MATH_ROOT_GAP] = 0.08f, [K_MATH_ROOT_GAP_DISPLAY] = 0.15f, [K_MATH_ROOT_RULE] = 0.06f,
        [K_MATH_ROOT_BEFORE] = 0.1f, [K_MATH_ROOT_AFTER] = -0.4f};
    float v = (int)id < K_COUNT(usual) ? usual[id] : 0;
    k_font_math_const(o->font, id, &v);
    return v * size;
}

static float rule(const Out *o, float size) { return K_MAX(dist(o, K_MATH_FRACTION_RULE, size), 0.8f); }

/* ---- marks ---- */

static FormulaMark *mark(Out *o) {
    FormulaMark m;
    memset(&m, 0, sizeof(m));
    if (o->f->n >= MAX_MARKS) o->f->n--; /* far beyond what fits on a screen */
    K_PUSH(o->f->v, o->f->n, o->f->cap, m);
    return &o->f->v[o->f->n - 1];
}

static void put_glyph(Out *o, const KFont *f, int glyph, float x, float y, float size) {
    FormulaMark *m = mark(o);
    m->font = f, m->glyph = glyph;
    m->x = x, m->y = y, m->size = size;
}

static void put_bar(Out *o, float x, float y, float w, float h) {
    FormulaMark *m = mark(o);
    m->x = x, m->y = y, m->w = w, m->h = h;
}

static Box open_box(const Out *o) {
    Box b;
    memset(&b, 0, sizeof(b));
    b.from = b.to = o->f->n;
    return b;
}

static void move(Out *o, const Box *b, float dx, float dy) {
    for (int i = b->from; i < b->to && i < o->f->n; i++) o->f->v[i].x += dx, o->f->v[i].y += dy;
}

/* Puts a part of `b` with its origin there, and makes `b` as tall as it needs. */
static void place(Out *o, Box *b, const Box *part, float x, float y) {
    move(o, part, x, y);
    b->asc = K_MAX(b->asc, part->asc - y);
    b->desc = K_MAX(b->desc, part->desc + y);
}

static Box close_box(const Out *o, Box b, float w) {
    b.w = w;
    b.to = o->f->n;
    return b;
}

/* ---- glyphs ---- */

/* The glyph of a character: in the mathematical font, as the plain letter, or in any other. */
static const KFont *find(const Out *o, u32 cp, u32 plain, int *g) {
    if ((*g = k_font_glyph(o->font, cp)) > 0) return o->font;
    if (plain && (*g = k_font_glyph(o->font, plain)) > 0) return o->font;
    const KFont *f = k_sysfont_for_char(plain ? plain : cp, 400, 0);
    *g = f ? k_font_glyph(f, plain ? plain : cp) : 0;
    return f ? f : o->font;
}

static Box one(Out *o, const KFont *f, int g, float size) {
    Box b = open_box(o);
    float r[4], at, w = k_font_advance(f, g) * size;
    if (k_font_bounds(f, g, r)) {
        float x = 0;
        b.asc = r[3] * size, b.desc = -r[1] * size;
        if (w <= 0) w = (r[2] - r[0]) * size, x = -r[0] * size; /* a mark that expects a letter before it */
        put_glyph(o, f, g, x, 0, size);
    }
    b.italic = k_font_math_italic(f, g) * size;
    if (k_font_math_accent(f, g, &at)) b.lean = at * size - w / 2;
    b.simple = 1;
    return close_box(o, b, w);
}

/* A form of the glyph of at least `want`, in one or several parts. Upright ones
 * are left around `middle`, above the baseline. */
static Box grown(Out *o, const KFont *f, int g, int upright, float want, float size, float middle) {
    KMathPart part[PARTS];
    float got = 0, r[4], lo = 1e9f, hi = -1e9f, wide = 0, shift = 0;
    Box b = open_box(o);
    int n = k_font_math_size(f, g, upright, want / size, part, PARTS, &got);
    if (!n) {
        if (!k_font_bounds(f, g, r)) return b;
        float has = (upright ? r[3] - r[1] : r[2] - r[0]) * size;
        if (has > 0 && has < want && upright) size *= K_MIN(want / has, 4); /* no larger ones: the same, enlarged */
        part[0].glyph = g, part[0].at = 0;
        n = 1;
    }
    for (int i = 0; i < n; i++) {
        float x = 0, y = 0;
        if (!k_font_bounds(f, part[i].glyph, r)) continue;
        if (upright) {
            y = -(part[i].at - (n > 1 ? r[1] : 0)) * size;
            lo = K_MIN(lo, -y + r[1] * size), hi = K_MAX(hi, -y + r[3] * size);
            wide = K_MAX(wide, k_font_advance(f, part[i].glyph) * size);
        } else {
            x = (part[i].at - r[0]) * size;
            lo = K_MIN(lo, r[1] * size), hi = K_MAX(hi, r[3] * size);
            wide = K_MAX(wide, x + r[2] * size);
        }
        put_glyph(o, f, part[i].glyph, x, y, size);
    }
    if (lo > hi) return b;
    b = close_box(o, b, wide);
    if (upright) shift = middle - (lo + hi) / 2;
    move(o, &b, 0, -shift);
    b.asc = hi + shift, b.desc = -(lo + shift);
    if (n == 1) b.italic = k_font_math_italic(f, part[0].glyph) * size;
    return b;
}

/* A bracket for what is as tall as that. */
static Box bracket(Out *o, u32 cp, float want, float size) {
    int g;
    const KFont *f = find(o, cp, 0, &g);
    Box b = one(o, f, g, size);
    if (want <= (b.asc + b.desc) * 1.02f) return b;
    o->f->n = b.from;
    b = grown(o, f, g, 1, want, size, dist(o, K_MATH_AXIS, size));
    b.simple = 0;
    return b;
}

static Box words(Out *o, const TexNode *n, float size) {
    const KFont *base = o->font;
    Box b = open_box(o);
    float x = 0, r[4];
    int last = 0;
    if (n->cp) base = k_sysfont("Cambria", n->cp == 1 ? 700 : 400, n->cp == 2);
    if (!base) base = o->font;
    for (const char *s = n->text; *s;) {
        u32 cp = k_utf8_next(&s, NULL);
        int g = k_font_glyph(base, cp);
        const KFont *f = g ? base : find(o, cp, 0, &g);
        if (f == base) x += k_font_kern(f, last, g) * size;
        last = f == base ? g : 0;
        if (k_font_bounds(f, g, r)) {
            put_glyph(o, f, g, x, 0, size);
            b.asc = K_MAX(b.asc, r[3] * size), b.desc = K_MAX(b.desc, -r[1] * size);
        }
        x += k_font_advance(f, g) * size;
    }
    return close_box(o, b, x);
}

/* ---- rows ---- */

/* In eighteenths of an em; + 10: only out of the scripts. */
static float between(int left, int right, int style) {
    static const u8 t[8][8] = {{0, 3, 14, 15, 0, 0, 0, 13},  {3, 3, 0, 15, 0, 0, 0, 13},   {14, 14, 0, 0, 14, 0, 0, 14}, {15, 15, 0, 0, 15, 0, 0, 15},
                               {0, 0, 0, 0, 0, 0, 0, 0},     {0, 3, 14, 15, 0, 0, 0, 13},  {13, 13, 0, 13, 13, 13, 13, 13}, {13, 3, 14, 15, 13, 0, 13, 13}};
    int v = t[left & 7][right & 7];
    if (v >= 10) v = style >= ST_SCRIPT ? 0 : v - 10;
    return (float)v / 18;
}

static Box row(Out *o, const TexNode *r, int style) {
    Box b = open_box(o);
    float x = 0, size = size_at(o, style), italic = 0;
    int left = -1, count = 0;
    for (const TexNode *n = r->first; n; n = n->next) {
        if (n->kind == N_SPACE) {
            x += n->size * size;
            continue;
        }
        int cls = n->cls;
        const TexNode *after = n->next;
        while (after && after->kind == N_SPACE) after = after->next;
        if (cls == C_BIN && (left < 0 || left == C_BIN || left == C_OP || left == C_REL || left == C_OPEN || left == C_PUNCT || !after || after->cls == C_REL || after->cls == C_CLOSE || after->cls == C_PUNCT))
            cls = C_ORD; /* a sign, not an operation */
        if (left >= 0) x += between(left, cls, style) * size;
        if (italic > 0 && (cls == C_CLOSE || cls == C_OPEN || n->kind == N_FENCE)) x += italic;
        Box c = layout(o, n, style);
        if (count++) place(o, &b, &c, x, 0);
        else move(o, &c, x, 0), b.asc = c.asc, b.desc = c.desc, b.italic = c.italic, b.lean = c.lean, b.simple = c.simple, b.large = c.large;
        x += c.w;
        italic = c.italic > 0.1f * size ? c.italic : 0; /* an f before a bracket */
        left = cls;
    }
    if (count > 1) b.italic = b.lean = 0, b.simple = b.large = 0;
    return close_box(o, b, x);
}

/* ---- fractions and roots ---- */

static Box fraction(Out *o, const TexNode *n, int style) {
    if (n->style >= 0) style = n->style;
    int show = style == ST_DISPLAY, inner = K_MIN(style + 1, ST_TINY);
    float size = size_at(o, style), axis = dist(o, K_MATH_AXIS, size), t = rule(o, size), side = 0.1f * size, up, down;
    Box b = open_box(o), a = layout(o, n->a, inner), d = layout(o, n->b, inner);
    float w = K_MAX(a.w, d.w);
    if (!n->bare) {
        up = K_MAX(dist(o, show ? K_MATH_NUM_UP_DISPLAY : K_MATH_NUM_UP, size), axis + t / 2 + dist(o, show ? K_MATH_NUM_GAP_DISPLAY : K_MATH_NUM_GAP, size) + a.desc);
        down = K_MAX(dist(o, show ? K_MATH_DEN_DOWN_DISPLAY : K_MATH_DEN_DOWN, size), -axis + t / 2 + dist(o, show ? K_MATH_DEN_GAP_DISPLAY : K_MATH_DEN_GAP, size) + d.asc);
    } else {
        up = dist(o, show ? K_MATH_STACK_UP_DISPLAY : K_MATH_STACK_UP, size);
        down = dist(o, show ? K_MATH_STACK_DOWN_DISPLAY : K_MATH_STACK_DOWN, size);
        float gap = up - a.desc + down - d.asc, least = dist(o, show ? K_MATH_STACK_GAP_DISPLAY : K_MATH_STACK_GAP, size);
        if (gap < least) up += (least - gap) / 2, down += (least - gap) / 2;
    }
    place(o, &b, &a, side + (w - a.w) / 2, -up);
    place(o, &b, &d, side + (w - d.w) / 2, down);
    if (!n->bare) put_bar(o, side, -axis - t / 2, w, t);
    return close_box(o, b, w + 2 * side);
}

static Box root(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), gap = dist(o, style == ST_DISPLAY ? K_MATH_ROOT_GAP_DISPLAY : K_MATH_ROOT_GAP, size), t = K_MAX(dist(o, K_MATH_ROOT_RULE, size), 0.8f), x = 0;
    int g;
    const KFont *f = find(o, 0x221A, 0, &g);
    Box b = open_box(o), in = layout(o, n->a, style);
    float asc = K_MAX(in.asc, 0.45f * size), desc = K_MAX(in.desc, 0), want = asc + desc + gap + t;
    Box sign = grown(o, f, g, 1, want, size, 0);
    float tall = sign.asc + sign.desc;
    if (tall > want) gap += (tall - want) / 2; /* the room left goes to both sides */
    float top = asc + gap + t;
    if (n->b) {
        float raise = 0.6f;
        Box index = layout(o, n->b, ST_TINY);
        k_font_math_const(o->font, K_MATH_ROOT_RAISE, &raise);
        float up = raise * tall - (tall - top) + index.desc, before = K_MAX(dist(o, K_MATH_ROOT_BEFORE, size), 0);
        place(o, &b, &index, before, -up);
        x = before + index.w + dist(o, K_MATH_ROOT_AFTER, size);
        if (x < 0) move(o, &index, -x, 0), x = 0;
    }
    place(o, &b, &sign, x, sign.asc - top);
    place(o, &b, &in, x + sign.w, 0);
    put_bar(o, x + sign.w - 0.5f, -top, in.w + 0.5f + 0.06f * size, t);
    b.asc = K_MAX(b.asc, top);
    return close_box(o, b, x + sign.w + in.w + 0.06f * size);
}

/* ---- scripts ---- */

static Box scripts(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), after = dist(o, K_MATH_SCRIPT_SPACE, size), up = 0, down = 0;
    int inner = K_MIN(style < ST_SCRIPT ? ST_SCRIPT : ST_TINY, ST_TINY);
    Box b = open_box(o), base = layout(o, n->a, style), sub, sup;
    b.asc = base.asc, b.desc = base.desc;
    if (n->b) sub = layout(o, n->b, inner);
    int primes = n->c && n->c->first && n->limits != 2;
    for (const TexNode *q = n->c ? n->c->first : NULL; q; q = q->next) primes &= q->kind == N_GLYPH && q->cp == 0x2032;
    if (n->c) sup = layout(o, n->c, primes ? style : inner);
    if (n->limits == 2 || (n->limits == 1 && style == ST_DISPLAY)) {
        float w = base.w, lean = base.large ? base.italic / 2 : 0;
        if (n->b) w = K_MAX(w, sub.w);
        if (n->c) w = K_MAX(w, sup.w);
        move(o, &base, (w - base.w) / 2, 0);
        if (n->b) {
            float y = base.desc + dist(o, K_MATH_LOWER_GAP, size) + sub.asc;
            if (base.large) y = K_MAX(y, base.desc + dist(o, K_MATH_LOWER_DROP, size));
            place(o, &b, &sub, (w - sub.w) / 2 - lean, y);
        }
        if (n->c) {
            float y = base.asc + dist(o, K_MATH_UPPER_GAP, size) + sup.desc;
            if (base.large) y = K_MAX(y, base.asc + dist(o, K_MATH_UPPER_RISE, size));
            place(o, &b, &sup, (w - sup.w) / 2 + lean, -y);
        }
        return close_box(o, b, w);
    }
    if (n->c) {
        up = K_MAX(dist(o, K_MATH_SUP_UP, size), dist(o, K_MATH_SUP_BOTTOM_MIN, size) + sup.desc);
        if (!base.simple || base.large) up = K_MAX(up, base.asc - dist(o, K_MATH_SUP_DROP, size));
    }
    if (n->b) {
        down = K_MAX(dist(o, K_MATH_SUB_DOWN, size), sub.asc - dist(o, K_MATH_SUB_TOP_MAX, size));
        if (!base.simple || base.large) down = K_MAX(down, base.desc + dist(o, K_MATH_SUB_DROP, size));
    }
    if (n->b && n->c) { /* not into each other */
        float gap = up - sup.desc + down - sub.asc, least = dist(o, K_MATH_SUB_SUP_GAP, size);
        if (gap < least) {
            float room = K_CLAMP(dist(o, K_MATH_SUP_BOTTOM_MAX, size) - (up - sup.desc), 0, least - gap);
            up += room;
            down += least - gap - room;
        }
    }
    if (primes) up = base.simple ? 0 : K_MAX(base.asc - 0.7f * size, 0); /* they are high in the font already */
    float w = base.w;
    if (n->b) {
        float x = base.w - (base.large ? base.italic : 0);
        place(o, &b, &sub, x, down);
        w = K_MAX(w, x + sub.w + after);
    }
    if (n->c) {
        float x = base.w + (base.large ? 0 : base.italic);
        place(o, &b, &sup, x, -up);
        w = K_MAX(w, x + sup.w + after);
    }
    return close_box(o, b, w);
}

static Box accent(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), gap = 0.08f * size, t = rule(o, size);
    Box b = open_box(o), a = layout(o, n->a, style), m;
    b.asc = a.asc, b.desc = a.desc;
    b.simple = a.simple && !n->wide;
    if (n->cp == '_') { /* a line, not a glyph */
        put_bar(o, 0, n->under ? a.desc + gap + t : -a.asc - gap - 2 * t, a.w, t);
        if (n->under) b.desc = a.desc + gap + 2 * t;
        else b.asc = a.asc + gap + 2 * t;
        return close_box(o, b, a.w);
    }
    int g;
    const KFont *f = find(o, n->cp, 0, &g);
    m = one(o, f, g, size);
    if (n->wide && a.w > m.w) {
        o->f->n = m.from;
        m = grown(o, f, g, 0, a.w * (n->cp == 0x302 || n->cp == 0x303 ? 0.9f : 1), size, 0);
    }
    float w = K_MAX(a.w, n->wide ? m.w : 0), x = (w - m.w) / 2 + (n->wide ? 0 : a.simple ? a.lean : 0);
    move(o, &a, (w - a.w) / 2, 0);
    if (n->under) place(o, &b, &m, x, a.desc + gap + m.asc);
    else if (n->cp >= 0x300 && n->cp < 0x370) place(o, &b, &m, x, -K_MAX(a.asc - dist(o, K_MATH_ACCENT_BASE, size), 0)); /* made to go over an x */
    else place(o, &b, &m, x, -(a.asc + gap + m.desc));
    return close_box(o, b, w);
}

static Box arrow(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), gap = 0.12f * size, w = 1.4f * size, axis = dist(o, K_MATH_AXIS, size);
    Box b = open_box(o), over = open_box(o), under = open_box(o);
    if (n->c) over = layout(o, n->c, ST_SCRIPT), w = K_MAX(w, over.w + 0.8f * size);
    if (n->b) under = layout(o, n->b, ST_SCRIPT), w = K_MAX(w, under.w + 0.8f * size);
    int g;
    const KFont *f = find(o, n->cp, 0, &g);
    Box a = grown(o, f, g, 0, w, size, 0);
    w = K_MAX(w, a.w);
    place(o, &b, &a, (w - a.w) / 2, 0);
    if (n->c) place(o, &b, &over, (w - over.w) / 2, -(K_MAX(a.asc, axis) + gap + over.desc));
    if (n->b) place(o, &b, &under, (w - under.w) / 2, K_MAX(a.desc, -axis) + gap + under.asc);
    return close_box(o, b, w);
}

/* ---- brackets ---- */

static Box fence(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), axis = dist(o, K_MATH_AXIS, size), x = 0, asc = 0, desc = 0;
    Box b = open_box(o);
    enum { MOST = 12 };
    Box part[MOST];
    int k = 0;
    for (const TexNode *q = n->first; q && k < MOST; q = q->next, k++) {
        part[k] = layout(o, q, style);
        asc = K_MAX(asc, part[k].asc), desc = K_MAX(desc, part[k].desc);
    }
    float want = 2 * K_MAX(asc - axis, desc + axis);
    want = K_MAX(want * 0.92f, want - 0.3f * size);
    if (n->cp) {
        Box c = bracket(o, n->cp, want, size);
        place(o, &b, &c, 0, 0);
        x = c.w;
    }
    k = 0;
    for (const TexNode *q = n->first; q && k < MOST; q = q->next, k++) {
        if (k && q->cp) {
            Box c = bracket(o, q->cp, want, size);
            place(o, &b, &c, x + 0.1f * size, 0);
            x += c.w + 0.2f * size;
        }
        place(o, &b, &part[k], x, 0);
        x += part[k].w;
    }
    if (n->cp2) {
        Box c = bracket(o, n->cp2, want, size);
        place(o, &b, &c, x, 0);
        x += c.w;
    }
    return close_box(o, b, x);
}

/* ---- tables ---- */

static Box table(Out *o, const TexNode *n, int style) {
    enum { COLS = 32, ROWS = 200 };
    float size = size_at(o, style), col[COLS], at[COLS + 1], h = 0, em = size, t = rule(o, size), side = n->bars ? 0.35f * em : 0;
    float lead = (n->tight ? 0.12f : 0.45f) * em, gap = (n->tight ? 0.5f : 0.9f) * em;
    int cols = 0, rows = 0, inner = style == ST_DISPLAY ? ST_TEXT : style;
    Box b = open_box(o), *v;
    memset(col, 0, sizeof(col));
    for (const TexNode *r = n->first; r && rows < ROWS; r = r->next, rows++) {
        int i = 0;
        for (const TexNode *c = r->first; c && i < COLS; c = c->next) i++;
        cols = K_MAX(cols, i);
    }
    if (!rows || !cols) return b;
    v = k_alloc((size_t)(rows * cols) * sizeof(*v));
    int k = 0;
    for (const TexNode *r = n->first; k < rows; r = r->next, k++) {
        const TexNode *c = r->first;
        for (int i = 0; i < cols; i++, c = c ? c->next : NULL) {
            Box *q = &v[k * cols + i];
            *q = c ? layout(o, c, inner) : open_box(o);
            col[i] = K_MAX(col[i], q->w);
        }
    }
    at[0] = side;
    for (int i = 0; i < cols; i++) at[i + 1] = at[i] + col[i] + (i + 1 == cols ? side : n->paired ? (i % 2 ? 1.6f * em : 0) : gap);
    float w = at[cols];
    k = 0;
    int letters = (int)strlen(n->align);
    for (const TexNode *r = n->first; k < rows; r = r->next, k++) {
        float asc = 0.6f * em, desc = 0.2f * em;
        if (r->rule) {
            put_bar(o, 0, h, w, t);
            h += t + lead / 2;
        }
        for (int i = 0; i < cols; i++) asc = K_MAX(asc, v[k * cols + i].asc), desc = K_MAX(desc, v[k * cols + i].desc);
        for (int i = 0; i < cols; i++) {
            Box *q = &v[k * cols + i];
            char to = letters ? n->align[i < letters ? i : n->paired ? i % 2 : letters - 1] : 'c';
            move(o, q, at[i] + (to == 'l' ? 0 : to == 'r' ? col[i] - q->w : (col[i] - q->w) / 2), h + asc);
        }
        h += asc + desc + (k + 1 < rows ? r->next && r->next->rule ? lead / 2 : lead : 0);
    }
    if (n->bare) {
        h += lead / 2;
        put_bar(o, 0, h, w, t);
        h += t;
    }
    for (int i = 0; i <= cols && i < 32; i++)
        if (n->bars >> i & 1) put_bar(o, i == 0 ? 0 : i == cols ? w - t : at[i] - gap / 2 - t / 2, 0, t, h);
    k_free(v);
    b = close_box(o, b, w);
    b.asc = h / 2 + dist(o, K_MATH_AXIS, size);
    b.desc = h - b.asc;
    move(o, &b, 0, -b.asc);
    return b;
}

/* ---- the rest ---- */

static Box boxed(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style), g = 0.35f * size, t = rule(o, size);
    Box b = open_box(o), a = layout(o, n->a, style);
    float w = a.w + 2 * g, asc = a.asc + g, h = asc + a.desc + g;
    place(o, &b, &a, g, 0);
    put_bar(o, 0, -asc, w, t);
    put_bar(o, 0, h - asc - t, w, t);
    put_bar(o, 0, -asc, t, h);
    put_bar(o, w - t, -asc, t, h);
    b.asc = asc, b.desc = h - asc;
    return close_box(o, b, w);
}

static Box struck(Out *o, const TexNode *n, int style) {
    int g;
    float size = size_at(o, style);
    Box b = open_box(o), a = layout(o, n->a, style);
    const KFont *f = find(o, '/', 0, &g);
    Box s = grown(o, f, g, 1, (a.asc + a.desc) * 1.15f, size, (a.asc - a.desc) / 2);
    b.asc = a.asc, b.desc = a.desc;
    place(o, &b, &s, (a.w - s.w) / 2, 0);
    return close_box(o, b, a.w);
}

static Box phantom(Out *o, const TexNode *n, int style) {
    Box a = layout(o, n->a, style);
    o->f->n = a.from;
    a.to = a.from;
    if (n->size == 1) a.asc = a.desc = 0;
    if (n->size == 2) a.w = 0;
    a.italic = a.lean = 0;
    return a;
}

static Box layout(Out *o, const TexNode *n, int style) {
    float size = size_at(o, style);
    Box b;
    int g;
    if (!n) return open_box(o);
    switch (n->kind) {
    case N_ROW: return row(o, n, style);
    case N_WORDS: return words(o, n, size);
    case N_FRAC: return fraction(o, n, style);
    case N_ROOT: return root(o, n, style);
    case N_SCRIPTS: return scripts(o, n, style);
    case N_ACCENT: return accent(o, n, style);
    case N_ARROW: return arrow(o, n, style);
    case N_FENCE: return fence(o, n, style);
    case N_DELIM: return n->cp ? bracket(o, n->cp, n->size * size, size) : open_box(o);
    case N_TABLE: return table(o, n, style);
    case N_STYLE: return layout(o, n->a, n->style >= 0 ? n->style : style);
    case N_BOXED: return boxed(o, n, style);
    case N_STRUCK: return struck(o, n, style);
    case N_PHANTOM: return phantom(o, n, style);
    case N_SPACE:
        b = open_box(o);
        b.w = n->size * size;
        return b;
    default: break;
    }
    const KFont *f = find(o, n->cp, n->cp2, &g);
    b = one(o, f, g, size);
    if (n->large && style == ST_DISPLAY) {
        float want = K_MAX(dist(o, K_MATH_DISPLAY_OPERATOR, size), (b.asc + b.desc) * 1.4f);
        o->f->n = b.from;
        b = grown(o, f, g, 1, want, size, dist(o, K_MATH_AXIS, size));
    }
    b.large = n->cls == C_OP;
    return b;
}

Formula *formula_make(const char *tex, size_t n, float size, int display) {
    KArena arena = {0};
    Formula *f = k_alloc(sizeof(*f));
    memset(f, 0, sizeof(*f));
    Out o = {f, face(), size};
    const TexNode *t = tex_read(&arena, tex, n, &f->unknown);
    if (o.font) {
        Box b = layout(&o, t, display ? ST_DISPLAY : ST_TEXT);
        f->w = K_MAX(b.w, 0), f->asc = b.asc, f->desc = b.desc;
        /* ink before the origin, as that of an accent wider than its letter */
        float left = 0, r[4];
        for (int i = 0; i < f->n; i++) {
            const FormulaMark *m = &f->v[i];
            if (m->font && k_font_bounds(m->font, m->glyph, r)) left = K_MIN(left, m->x + r[0] * m->size);
        }
        for (int i = 0; i < f->n; i++) f->v[i].x -= left;
        f->w += b.italic - left;
    }
    k_arena_free(&arena);
    return f;
}

void formula_free(Formula *f) {
    if (!f) return;
    k_free(f->v);
    k_free(f);
}

const Formula *formula_get(const char *tex, size_t n, float size, int display) {
    static struct { u64 key; u32 used; Formula *f; } memo[512];
    static u32 now;
    struct { float size; int display; } how = {size, display};
    u64 key = k_hash(tex, n, k_hash(&how, sizeof(how), 7)) | 1;
    int old = 0;
    now++;
    for (int i = 0; i < K_COUNT(memo); i++) {
        if (memo[i].key == key) {
            memo[i].used = now;
            return memo[i].f;
        }
        if (memo[i].used < memo[old].used) old = i;
    }
    formula_free(memo[old].f);
    memo[old].key = key, memo[old].used = now;
    return memo[old].f = formula_make(tex, n, size, display);
}

/* ---- inside a text ---- */

static int blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static const char *seek(const char *s, const char *end, const char *what) {
    size_t n = strlen(what);
    for (; s + n <= end; s++) {
        if (!strncmp(s, what, n)) return s;
        if (*s == '\\' && s + 1 < end) s++;
    }
    return NULL;
}

const char *formula_find(const char *s, const char *end, const char **a, const char **b, int *display) {
    if (end - s < 3) return NULL;
    *display = 0;
    *a = s + 2;
    if (*s == '\\') {
        if (s[1] == '(' || s[1] == '[') {
            *display = s[1] == '[';
            *b = seek(s + 2, end, s[1] == '(' ? "\\)" : "\\]");
            return *b ? *b + 2 : NULL;
        }
        if (end - s < 14 || strncmp(s, "\\begin{", 7)) return NULL;
        const char *z = memchr(s, '}', (size_t)(end - s));
        size_t n = z ? (size_t)(z - s) - 7 : 0;
        if (!n || n > 20) return NULL;
        int deep = 0;
        *a = s;
        *display = 1;
        for (const char *p = s; p + n + 5 < end; p++) {
            if (*p != '\\') continue;
            if ((size_t)(end - p) > n + 7 && !strncmp(p, "\\begin{", 7) && !strncmp(p + 7, s + 7, n + 1)) deep++;
            else if (!strncmp(p, "\\end{", 5) && !strncmp(p + 5, s + 7, n + 1) && !--deep) return *b = p + n + 6;
            else if (p[1] == '\\') p++;
        }
        return NULL;
    }
    if (*s != '$') return NULL;
    if (s[1] == '$') {
        *display = 1;
        *b = seek(s + 2, end, "$$");
        return *b && *b > *a ? *b + 2 : NULL;
    }
    if (blank(s[1])) return NULL;
    *a = s + 1;
    int deep = 0;
    for (const char *p = s + 1; p < end; p++) {
        if (*p == '\\' && p + 1 < end) p++;
        else if (*p == '{') deep++;
        else if (*p == '}') deep -= deep > 0;
        else if (*p == '\n' && p + 1 < end && p[1] == '\n') return NULL;
        else if (*p == '$' && !deep) {
            if (blank(p[-1]) || (p + 1 < end && p[1] >= '0' && p[1] <= '9')) return NULL; /* it was money */
            *b = p;
            return p + 1;
        }
    }
    return NULL;
}
