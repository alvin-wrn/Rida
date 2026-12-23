/*
 * The machinery of GSUB and GPOS: every lookup type except reverse chaining's
 * rare multi-pass uses. Damaged tables read as zeros and a budget stops lookups
 * that call each other for ever.
 */
#include "ot.h"

#define MAX_CONTEXT 64

typedef struct Run {
    const OtPlan *p;
    const KSfnt *s;
    KTable t;
    KGlyphs *g;
    int flag, set;     /* of the current lookup */
    int value, depth, budget;
    int ligs;
    float unit;
} Run;

static int coverage(KTable t, size_t at, int g) {
    int fmt = k_t16(t, at), lo = 0, hi = k_t16(t, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        size_t r = at + 4 + (size_t)mid * (fmt == 1 ? 2 : 6);
        int a = k_t16(t, r), b = fmt == 1 ? a : k_t16(t, r + 2);
        if (g < a) hi = mid - 1;
        else if (g > b) lo = mid + 1;
        else return fmt == 1 ? mid : k_t16(t, r + 4) + g - a;
    }
    return -1;
}

static int class_of(KTable t, size_t at, int g) {
    if (k_t16(t, at) == 1) {
        int first = k_t16(t, at + 2), n = k_t16(t, at + 4);
        return g >= first && g < first + n ? k_t16(t, at + 6 + (size_t)(g - first) * 2) : 0;
    }
    int lo = 0, hi = k_t16(t, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        size_t r = at + 4 + (size_t)mid * 6;
        if (g < k_t16(t, r)) hi = mid - 1;
        else if (g > k_t16(t, r + 2)) lo = mid + 1;
        else return k_t16(t, r + 4);
    }
    return 0;
}

int ot_class(const KSfnt *s, int g) {
    int at = s ? k_t16(s->gdef, 4) : 0;
    return at ? class_of(s->gdef, (size_t)at, g) : 0;
}

static void classify(const KSfnt *s, KGlyph *g) {
    int c = ot_class(s, g->glyph);
    if (c) g->cls = (u8)c;
}

/* ---- which lookups ------------------------------------------------------------ */

void ot_plan(OtPlan *p, const KFont *f, int gpos, const u32 *scripts, u32 lang) {
    memset(p, 0, sizeof(*p));
    p->s = f->sfnt;
    p->gpos = gpos;
    p->fresh = -1;
    if (!p->s) return;
    KTable t = gpos ? p->s->gpos : p->s->gsub;
    size_t list = (size_t)k_t16(t, 4), at = 0;
    int n = t.n >= 10 ? k_t16(t, list) : 0;
    for (int k = 0; scripts[k] && !at; k++)
        for (int i = 0; i < n && !at; i++)
            if (k_t32(t, list + 2 + (size_t)i * 6) == scripts[k]) at = list + (size_t)k_t16(t, list + 6 + (size_t)i * 6), p->fresh = k == 0;
    if (!at) return;
    size_t sys = k_t16(t, at) ? at + (size_t)k_t16(t, at) : 0;
    for (int i = 0, m = k_t16(t, at + 2); lang && i < m; i++)
        if (k_t32(t, at + 4 + (size_t)i * 6) == lang) sys = at + (size_t)k_t16(t, at + 8 + (size_t)i * 6);
    p->sys = sys;
}

void ot_add(OtPlan *p, u32 tag, int stage, u32 mask, int value) {
    if (!p->s || !p->sys) return;
    KTable t = p->gpos ? p->s->gpos : p->s->gsub;
    size_t feats = (size_t)k_t16(t, 6);
    int nl = k_t16(t, (size_t)k_t16(t, 8)), nf = k_t16(t, p->sys + 4), req = k_t16(t, p->sys + 2);
    for (int i = -1; i < nf; i++) {
        int k = i < 0 ? req : k_t16(t, p->sys + 6 + (size_t)i * 2);
        size_t r = feats + 2 + (size_t)k * 6;
        if ((i < 0 && k == 0xFFFF) || k >= k_t16(t, feats) || k_t32(t, r) != tag) continue;
        size_t f = feats + (size_t)k_t16(t, r + 4);
        for (int j = 0, m = k_t16(t, f + 2); j < m; j++) {
            OtLookup l = {k_t16(t, f + 4 + (size_t)j * 2), stage, value, mask};
            int at = p->n, same = 0;
            if (l.index >= nl || p->n > 4000) continue;
            while (at && (p->v[at - 1].stage > stage || (p->v[at - 1].stage == stage && p->v[at - 1].index > l.index))) at--;
            for (int q = at; q-- > 0 && p->v[q].stage == stage && p->v[q].index == l.index && !same;)
                if (p->v[q].value == value) p->v[q].mask |= mask, same = 1;
            if (same) continue;
            K_PUSH(p->v, p->n, p->cap, l);
            memmove(p->v + at + 1, p->v + at, (size_t)(p->n - 1 - at) * sizeof(l));
            p->v[at] = l;
        }
    }
}

void ot_plan_free(OtPlan *p) { k_free(p->v); }

/* ---- walking over what a lookup ignores ------------------------------------------ */

static int ignored(const Run *r, const KGlyph *g) {
    if (r->flag & 2 && g->cls == OT_BASE) return 1;
    if (r->flag & 4 && g->cls == OT_LIG) return 1;
    if (g->cls != OT_MARK) return 0;
    if (r->flag & 8) return 1;
    KTable d = r->s->gdef;
    if (r->flag & 16) {
        size_t sets = (size_t)k_t16(d, 12);
        if (k_t16(d, 2) < 2 || !sets || r->set >= k_t16(d, sets + 2)) return 1;
        return coverage(d, sets + k_t32(d, sets + 4 + (size_t)r->set * 4), g->glyph) < 0;
    }
    int type = r->flag >> 8 & 255, at = k_t16(d, 10);
    return type && at && class_of(d, (size_t)at, g->glyph) != type;
}

static int step(const Run *r, int i, int dir) {
    do i += dir;
    while (i >= 0 && i < r->g->n && ignored(r, &r->g->v[i]));
    return i >= 0 && i < r->g->n ? i : -1;
}

/* ---- substitution ------------------------------------------------------------------- */

static void put(const Run *r, KGlyph *g, int glyph) {
    g->glyph = glyph;
    g->changed = 1;
    classify(r->s, g);
}

static int single(Run *r, size_t p, int i) {
    KTable t = r->t;
    KGlyph *g = &r->g->v[i];
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g->glyph);
    if (cov < 0) return 0;
    if (k_t16(t, p) == 1) put(r, g, (g->glyph + k_t16(t, p + 4)) & 0xFFFF);
    else if (cov < k_t16(t, p + 4)) put(r, g, k_t16(t, p + 6 + (size_t)cov * 2));
    else return 0;
    return 1;
}

static int multiple(Run *r, size_t p, int i) {
    KTable t = r->t;
    KGlyphs *g = r->g;
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g->v[i].glyph);
    if (cov < 0 || cov >= k_t16(t, p + 4)) return 0;
    size_t seq = p + (size_t)k_t16(t, p + 6 + (size_t)cov * 2);
    int n = k_t16(t, seq);
    if (n > 32 || g->n + n > 20000) return 0;
    KGlyph one = g->v[i];
    if (!n) {
        memmove(g->v + i, g->v + i + 1, (size_t)(g->n - i - 1) * sizeof(one));
        g->n--;
        return 1;
    }
    for (int k = 1; k < n; k++) K_PUSH(g->v, g->n, g->cap, one);
    memmove(g->v + i + n, g->v + i + 1, (size_t)(g->n - i - n) * sizeof(one));
    for (int k = 0; k < n; k++) {
        g->v[i + k] = one;
        put(r, &g->v[i + k], k_t16(t, seq + 2 + (size_t)k * 2));
    }
    return n;
}

static int alternate(Run *r, size_t p, int i) {
    KTable t = r->t;
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), r->g->v[i].glyph);
    if (cov < 0 || cov >= k_t16(t, p + 4)) return 0;
    size_t set = p + (size_t)k_t16(t, p + 6 + (size_t)cov * 2);
    if (r->value < 1 || r->value > k_t16(t, set)) return 0;
    put(r, &r->g->v[i], k_t16(t, set + (size_t)r->value * 2));
    return 1;
}

static int ligature(Run *r, size_t p, int i) {
    KTable t = r->t;
    KGlyphs *g = r->g;
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g->v[i].glyph);
    if (cov < 0 || cov >= k_t16(t, p + 4)) return 0;
    size_t set = p + (size_t)k_t16(t, p + 6 + (size_t)cov * 2);
    for (int k = 0, count = k_t16(t, set); k < count; k++) {
        size_t lig = set + (size_t)k_t16(t, set + 2 + (size_t)k * 2);
        int parts = k_t16(t, lig + 2), at[MAX_CONTEXT], ok = parts >= 1 && parts <= MAX_CONTEXT, j = i;
        at[0] = i;
        for (int c = 1; ok && c < parts; c++) {
            j = step(r, j, 1);
            ok = j >= 0 && g->v[j].glyph == k_t16(t, lig + 2 + (size_t)c * 2) && g->v[j].syllable == g->v[i].syllable;
            if (ok) at[c] = j;
        }
        if (!ok) continue;
        int id = ++r->ligs & 255, marks = 1, out = i + 1, c = 1;
        for (int q = 0; q < parts; q++) marks &= g->v[at[q]].cls == OT_MARK;
        put(r, &g->v[i], k_t16(t, lig));
        if (parts > 1) {
            g->v[i].ligated = 1;
            if (!marks) g->v[i].lig = (u8)id, g->v[i].part = 0;
        }
        for (int q = i + 1; q <= at[parts - 1]; q++) { /* marks in between stay, knowing their part */
            if (c < parts && q == at[c]) {
                if (g->v[q].cluster < g->v[i].cluster) g->v[i].cluster = g->v[q].cluster;
                c++;
                continue;
            }
            if (!marks) g->v[q].lig = (u8)id, g->v[q].part = (u8)c;
            g->v[out++] = g->v[q];
        }
        for (int q = at[parts - 1] + 1; q < g->n && g->v[q].cls == OT_MARK && !marks; q++) g->v[q].lig = (u8)id, g->v[q].part = (u8)parts;
        memmove(g->v + out, g->v + at[parts - 1] + 1, (size_t)(g->n - at[parts - 1] - 1) * sizeof(KGlyph));
        g->n -= at[parts - 1] + 1 - out;
        return 1;
    }
    return 0;
}

static int matches(const Run *r, int fmt, size_t base, size_t classes, int want, int g) {
    if (fmt == 1) return g == want;
    if (fmt == 2) return class_of(r->t, classes, g) == want;
    return coverage(r->t, base + (size_t)want, g) >= 0;
}

/* `n` values at `list` against the glyphs from i on in one direction. */
static int follow(const Run *r, int fmt, size_t base, size_t classes, size_t list, int n, int i, int dir, int *at) {
    for (int k = 0; k < n; k++) {
        i = step(r, i, dir);
        if (i < 0 || !matches(r, fmt, base, classes, k_t16(r->t, list + (size_t)k * 2), r->g->v[i].glyph)) return 0;
        if (at) at[k + 1] = i;
    }
    return 1;
}

static int apply_one(Run *r, int lookup, int i);

/* The nested lookups of a context that matched. Returns how far it reached. */
static int nested(Run *r, size_t rec, int n, int *at, int len) {
    int flag = r->flag, set = r->set, end = at[len - 1] + 1;
    for (int k = 0; k < n; k++) {
        int seq = k_t16(r->t, rec + (size_t)k * 4), before = r->g->n;
        if (seq >= len || at[seq] >= r->g->n) continue;
        apply_one(r, k_t16(r->t, rec + 2 + (size_t)k * 4), at[seq]);
        int d = r->g->n - before;
        end += d;
        for (int q = seq + 1; d && q < len; q++) at[q] = K_MAX(at[q] + d, at[seq]);
    }
    r->flag = flag;
    r->set = set;
    return K_MAX(end, 0);
}

/* Contexts, chained or not, in their three formats. Returns the end + 1. */
static int context(Run *r, size_t p, int i, int chain) {
    KTable t = r->t;
    int fmt = k_t16(t, p), g = r->g->v[i].glyph, at[MAX_CONTEXT];
    at[0] = i;
    if (fmt == 3) {
        size_t q = p + 2, back = 0, ahead = 0;
        int nb = 0, na = 0, n, recs = 0;
        if (chain) nb = k_t16(t, q), back = q + 2, q = back + (size_t)nb * 2;
        n = k_t16(t, q);
        size_t in = q + (chain ? 2 : 4);
        if (!chain) recs = k_t16(t, q + 2);
        q = in + (size_t)n * 2;
        if (chain) na = k_t16(t, q), ahead = q + 2, q = ahead + (size_t)na * 2, recs = k_t16(t, q), q += 2;
        if (n < 1 || n > MAX_CONTEXT || coverage(t, p + (size_t)k_t16(t, in), g) < 0) return 0;
        if (!follow(r, 3, p, 0, in + 2, n - 1, i, 1, at) || !follow(r, 3, p, 0, back, nb, i, -1, NULL) ||
            !follow(r, 3, p, 0, ahead, na, at[n - 1], 1, NULL))
            return 0;
        return nested(r, q, recs, at, n) + 1;
    }
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g);
    if (cov < 0 || (fmt != 1 && fmt != 2)) return 0;
    size_t cb = 0, ci = 0, ca = 0, sets = p + 4;
    if (fmt == 2) {
        if (chain) cb = p + (size_t)k_t16(t, p + 4), ci = p + (size_t)k_t16(t, p + 6), ca = p + (size_t)k_t16(t, p + 8), sets = p + 10;
        else ci = p + (size_t)k_t16(t, p + 4), sets = p + 6;
        cov = class_of(t, ci, g);
    }
    if (cov >= k_t16(t, sets) || !k_t16(t, sets + 2 + (size_t)cov * 2)) return 0;
    size_t set = p + (size_t)k_t16(t, sets + 2 + (size_t)cov * 2);
    for (int k = 0, m = k_t16(t, set); k < m && r->budget-- > 0; k++) {
        size_t q = set + (size_t)k_t16(t, set + 2 + (size_t)k * 2), back = 0, ahead = 0, in;
        int nb = 0, na = 0, n, recs;
        if (chain) {
            nb = k_t16(t, q), back = q + 2, q = back + (size_t)nb * 2;
            n = k_t16(t, q), in = q + 2, q = in + (size_t)K_MAX(n - 1, 0) * 2;
            na = k_t16(t, q), ahead = q + 2, q = ahead + (size_t)na * 2;
            recs = k_t16(t, q), q += 2;
        } else {
            n = k_t16(t, q), recs = k_t16(t, q + 2), in = q + 4, q = in + (size_t)K_MAX(n - 1, 0) * 2;
        }
        if (n < 1 || n > MAX_CONTEXT) continue;
        if (follow(r, fmt, 0, ci, in, n - 1, i, 1, at) && follow(r, fmt, 0, cb, back, nb, i, -1, NULL) &&
            follow(r, fmt, 0, ca, ahead, na, at[n - 1], 1, NULL))
            return nested(r, q, recs, at, n) + 1;
    }
    return 0;
}

static int reverse(Run *r, size_t p, int i) {
    KTable t = r->t;
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), r->g->v[i].glyph), nb = k_t16(t, p + 4);
    size_t q = p + 6 + (size_t)nb * 2;
    int na = k_t16(t, q);
    if (cov < 0 || !follow(r, 3, p, 0, p + 6, nb, i, -1, NULL) || !follow(r, 3, p, 0, q + 2, na, i, 1, NULL)) return 0;
    q += 2 + (size_t)na * 2;
    if (cov >= k_t16(t, q)) return 0;
    put(r, &r->g->v[i], k_t16(t, q + 2 + (size_t)cov * 2));
    return 1;
}

/* ---- positioning ------------------------------------------------------------------------ */

static size_t value_size(int fmt) {
    size_t n = 0;
    for (; fmt; fmt &= fmt - 1) n += 2;
    return n;
}

static void value(const Run *r, KGlyph *g, size_t at, int fmt) {
    float v[4] = {0, 0, 0, 0};
    for (int k = 0; k < 4; k++)
        if (fmt >> k & 1) v[k] = (float)k_ts16(r->t, at) * r->unit, at += 2;
    g->x += v[0];
    g->y += v[1];
    g->adv += v[2];
}

static int adjust(Run *r, size_t p, int i) {
    KTable t = r->t;
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), r->g->v[i].glyph), fmt = k_t16(t, p + 4);
    if (cov < 0) return 0;
    if (k_t16(t, p) == 1) value(r, &r->g->v[i], p + 6, fmt);
    else if (cov < k_t16(t, p + 6)) value(r, &r->g->v[i], p + 8 + (size_t)cov * value_size(fmt), fmt);
    return 1;
}

static int pair(Run *r, size_t p, int i) {
    KTable t = r->t;
    KGlyph *a = &r->g->v[i];
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), a->glyph), j;
    if (cov < 0 || (j = step(r, i, 1)) < 0) return 0;
    KGlyph *b = &r->g->v[j];
    int f1 = k_t16(t, p + 4), f2 = k_t16(t, p + 6);
    size_t s1 = value_size(f1), size = s1 + value_size(f2), at = 0;
    if (k_t16(t, p) == 1) {
        size_t set = p + (size_t)k_t16(t, p + 10 + (size_t)cov * 2);
        int lo = 0, hi = k_t16(t, set) - 1;
        while (lo <= hi && !at) {
            int mid = (lo + hi) / 2;
            size_t rec = set + 2 + (size_t)mid * (size + 2);
            int g = k_t16(t, rec);
            if (g == b->glyph) at = rec + 2;
            else if (g < b->glyph) lo = mid + 1;
            else hi = mid - 1;
        }
    } else {
        int c1 = class_of(t, p + (size_t)k_t16(t, p + 8), a->glyph), c2 = class_of(t, p + (size_t)k_t16(t, p + 10), b->glyph);
        int n2 = k_t16(t, p + 14);
        if (c1 < k_t16(t, p + 12) && c2 < n2) at = p + 16 + (size_t)(c1 * n2 + c2) * size;
    }
    if (!at) return 0;
    value(r, a, at, f1);
    value(r, b, at + s1, f2);
    return f2 ? j + 1 - i : j - i;
}

static int anchor(const Run *r, size_t at, float *x, float *y) {
    if (!k_t16(r->t, at)) return 0;
    *x = (float)k_ts16(r->t, at + 2) * r->unit;
    *y = (float)k_ts16(r->t, at + 4) * r->unit;
    return 1;
}

static int cursive(Run *r, size_t p, int i) {
    KTable t = r->t;
    size_t cov = p + (size_t)k_t16(t, p + 2);
    int j = step(r, i, 1), a, b;
    float ex, ey, nx, ny;
    if (j < 0 || (a = coverage(t, cov, r->g->v[i].glyph)) < 0 || (b = coverage(t, cov, r->g->v[j].glyph)) < 0) return 0;
    int out = k_t16(t, p + 8 + (size_t)a * 4), in = k_t16(t, p + 6 + (size_t)b * 4);
    if (!out || !in || !anchor(r, p + (size_t)out, &ex, &ey) || !anchor(r, p + (size_t)in, &nx, &ny)) return 0;
    KGlyph *g = &r->g->v[i], *h = &r->g->v[j];
    if (r->p->rtl) {
        float d = ex + g->x;
        g->adv -= d;
        g->x -= d;
        h->adv = nx + h->x;
    } else {
        float d = nx + h->x;
        g->adv = ex + g->x;
        h->adv -= d;
        h->x -= d;
    }
    if (r->flag & 1) g->chain = j - i, g->rise = ny - ey;
    else h->chain = i - j, h->rise = ey - ny;
    return 1;
}

/* A mark on what is before it: 4 a base, 5 a ligature, 6 another mark. */
static int attach(Run *r, size_t p, int i, int type) {
    KTable t = r->t;
    KGlyph *m = &r->g->v[i];
    int cov = coverage(t, p + (size_t)k_t16(t, p + 2), m->glyph), j = i, flag = r->flag;
    if (cov < 0) return 0;
    r->flag = type == 6 ? flag & ~14 : 8;
    j = step(r, i, -1);
    r->flag = flag;
    if (j < 0) return 0;
    const KGlyph *b = &r->g->v[j];
    if (type == 6 && (b->cls != OT_MARK || (b->lig != m->lig && b->lig && m->lig) || (b->lig == m->lig && b->part != m->part))) return 0;
    int to = coverage(t, p + (size_t)k_t16(t, p + 4), b->glyph), classes = k_t16(t, p + 6);
    size_t marks = p + (size_t)k_t16(t, p + 8), bases = p + (size_t)k_t16(t, p + 10), from = bases;
    if (to < 0 || to >= k_t16(t, bases)) return 0;
    int cls = k_t16(t, marks + 2 + (size_t)cov * 4), row = to;
    if (cls >= classes) return 0;
    if (type == 5) {
        from = bases + (size_t)k_t16(t, bases + 2 + (size_t)to * 2);
        int parts = k_t16(t, from);
        if (!parts) return 0;
        row = (m->lig == b->lig && m->part && m->part <= parts ? m->part : parts) - 1;
    }
    int off = k_t16(t, from + 2 + (size_t)(row * classes + cls) * 2);
    float bx, by, mx, my;
    if (!off || !anchor(r, from + (size_t)off, &bx, &by) || !anchor(r, marks + (size_t)k_t16(t, marks + 4 + (size_t)cov * 4), &mx, &my)) return 0;
    m->x = bx - mx;
    m->y = by - my;
    m->back = i - j;
    return 1;
}

/* ---- running ------------------------------------------------------------------------------- */

/* Applies a lookup at one place. Returns how many glyphs to go on, 0 = not here. */
static int apply_one(Run *r, int lookup, int i) {
    KTable t = r->t;
    size_t looks = (size_t)k_t16(t, 8), lk;
    if (lookup >= k_t16(t, looks) || r->depth > 8 || r->budget-- <= 0) return 0;
    lk = looks + (size_t)k_t16(t, looks + 2 + (size_t)lookup * 2);
    int type = k_t16(t, lk), ns = k_t16(t, lk + 4), done = 0;
    r->flag = k_t16(t, lk + 2);
    r->set = r->flag & 16 ? k_t16(t, lk + 6 + (size_t)ns * 2) : 0;
    if (ignored(r, &r->g->v[i])) return 0;
    r->depth++;
    for (int j = 0; j < ns && !done; j++) {
        size_t p = lk + (size_t)k_t16(t, lk + 6 + (size_t)j * 2);
        int ty = type;
        if (ty == (r->p->gpos ? 9 : 7)) ty = k_t16(t, p + 2), p += k_t32(t, p + 4);
        if (p + 6 > t.n) continue;
        if (r->p->gpos) {
            switch (ty) {
            case 1: done = adjust(r, p, i); break;
            case 2: done = pair(r, p, i); break;
            case 3: done = cursive(r, p, i); break;
            case 4: case 5: case 6: done = attach(r, p, i, ty); break;
            case 7: case 8: done = context(r, p, i, ty == 8); break;
            }
            if (ty >= 7 && done) done = K_MAX(done - 1 - i, 1);
        } else {
            switch (ty) {
            case 1: done = single(r, p, i); break;
            case 2: done = multiple(r, p, i); break;
            case 3: done = alternate(r, p, i); break;
            case 4: done = ligature(r, p, i); break;
            case 5: case 6:
                done = context(r, p, i, ty == 6);
                if (done) done = K_MAX(done - 1 - i, 1);
                break;
            case 8: done = reverse(r, p, i); break;
            }
        }
    }
    r->depth--;
    return done;
}

static int is_reverse(KTable t, int lookup) {
    size_t looks = (size_t)k_t16(t, 8), lk = looks + (size_t)k_t16(t, looks + 2 + (size_t)lookup * 2);
    int type = k_t16(t, lk);
    if (type == 7) type = k_t16(t, lk + (size_t)k_t16(t, lk + 6) + 2);
    return type == 8;
}

void ot_apply(const OtPlan *p, int stage, KGlyphs *g) {
    if (!p->n) return;
    Run r = {p, p->s, p->gpos ? p->s->gpos : p->s->gsub, g, 0, 0, 1, 0, 2000 + g->n * 400, 0, 1.0f / (float)p->s->units};
    for (int k = 0; k < p->n; k++) {
        const OtLookup *l = &p->v[k];
        if (stage >= 0 && l->stage != stage) continue;
        r.value = l->value;
        if (!p->gpos && is_reverse(r.t, l->index)) {
            for (int i = g->n; i-- > 0;)
                if (g->v[i].mask & l->mask) apply_one(&r, l->index, i);
            continue;
        }
        for (int i = 0; i < g->n;) {
            int n = g->v[i].mask & l->mask ? apply_one(&r, l->index, i) : 0;
            i += K_MAX(n, 1);
        }
    }
}

int ot_would(const OtPlan *p, u32 mask, const int *ids, int n) {
    KGlyph v[8];
    int hit = 0;
    if (n > K_COUNT(v)) return 0;
    for (int k = 0; k < p->n && !hit; k++) {
        if (!(p->v[k].mask & mask)) continue;
        KGlyphs g = {k_alloc((size_t)n * sizeof(KGlyph)), n, n};
        for (int i = 0; i < n; i++) {
            g.v[i].glyph = ids[i];
            g.v[i].cls = OT_BASE;
            classify(p->s, &g.v[i]);
        }
        Run r = {p, p->s, p->s->gsub, &g, 0, 0, 1, 0, 1000, 0, 1};
        apply_one(&r, p->v[k].index, 0);
        /* only counts when it takes them all: a ligature, or the lone glyph */
        hit = g.n < n || (n == 1 && g.v[0].glyph != ids[0]);
        k_free(g.v);
    }
    return hit;
}