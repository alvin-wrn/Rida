/* TrueType quadratic outlines, simple and composite. */
#include "sfnt.h"

static KTable glyph_data(const KFont *f, int g) {
    const KSfnt *s = f->sfnt;
    KTable t = {NULL, 0};
    u32 a, b;
    if (s->long_loca) {
        a = k_t32(s->loca, (size_t)g * 4);
        b = k_t32(s->loca, (size_t)g * 4 + 4);
    } else {
        a = (u32)k_t16(s->loca, (size_t)g * 2) * 2;
        b = (u32)k_t16(s->loca, (size_t)g * 2 + 2) * 2;
    }
    if (b > s->glyf.n) b = (u32)s->glyf.n;
    if ((u64)a + 10 <= b) {
        t.p = s->glyf.p + a;
        t.n = b - a;
    }
    return t;
}

typedef struct Point { float x, y; int on; } Point;

static void contour(KPath *out, const Point *p, int n, KMat m) {
    if (n < 2) return;
    /* start on a real point, or midway between two control points */
    int s = 0;
    while (s < n && !p[s].on) s++;
    Point start;
    if (s < n) {
        start = p[s];
    } else {
        s = n - 1;
        start.x = (p[n - 1].x + p[0].x) / 2;
        start.y = (p[n - 1].y + p[0].y) / 2;
        start.on = 1;
    }
    KPt q = k_mat_apply(m, start.x, start.y);
    k_path_move(out, q.x, q.y);
    Point ctl = {0, 0, 0};
    int have = 0;
    for (int i = 1; i <= n; i++) {
        Point c = i == n ? start : p[(s + i) % n];
        if (i == n && !p[s].on) c = p[s];
        if (c.on) {
            KPt e = k_mat_apply(m, c.x, c.y);
            if (have) {
                KPt k = k_mat_apply(m, ctl.x, ctl.y);
                k_path_quad(out, k.x, k.y, e.x, e.y);
            } else {
                k_path_line(out, e.x, e.y);
            }
            have = 0;
        } else {
            if (have) {
                KPt k = k_mat_apply(m, ctl.x, ctl.y), e = k_mat_apply(m, (ctl.x + c.x) / 2, (ctl.y + c.y) / 2);
                k_path_quad(out, k.x, k.y, e.x, e.y);
            }
            ctl = c;
            have = 1;
        }
    }
    if (have) {
        KPt k = k_mat_apply(m, ctl.x, ctl.y), e = k_mat_apply(m, start.x, start.y);
        k_path_quad(out, k.x, k.y, e.x, e.y);
    }
    k_path_close(out);
}

static int simple(KTable t, int nc, KPath *out, KMat m) {
    int np = k_t16(t, 10 + (size_t)(nc - 1) * 2) + 1;
    size_t at = 10 + (size_t)nc * 2;
    at += 2 + (size_t)k_t16(t, at);
    if (np > 20000 || at >= t.n) return 0;
    Point *p = k_alloc((size_t)np * sizeof(*p));
    u8 *flags = k_alloc((size_t)np);
    for (int i = 0; i < np && at < t.n;) {
        u8 fl = t.p[at++];
        int rep = 1;
        if ((fl & 8) && at < t.n) rep += t.p[at++];
        while (rep-- && i < np) flags[i++] = fl;
    }
    for (int axis = 0; axis < 2; axis++) {
        int shortbit = axis ? 4 : 2, samebit = axis ? 32 : 16, v = 0;
        for (int i = 0; i < np; i++) {
            if (flags[i] & shortbit) {
                int d = at < t.n ? t.p[at] : 0;
                at++;
                v += flags[i] & samebit ? d : -d;
            } else if (!(flags[i] & samebit)) {
                v += k_ts16(t, at);
                at += 2;
            }
            if (axis) p[i].y = (float)v;
            else p[i].x = (float)v;
            p[i].on = flags[i] & 1;
        }
    }
    int first = 0;
    for (int c = 0; c < nc; c++) {
        int last = k_t16(t, 10 + (size_t)c * 2);
        if (last >= np || last < first) break;
        contour(out, p + first, last - first + 1, m);
        first = last + 1;
    }
    k_free(flags);
    k_free(p);
    return 1;
}

static int outline(const KFont *f, int g, KPath *out, KMat m, int depth, int *budget) {
    if (g < 0 || g >= f->glyphs || depth > 6 || --*budget < 0) return 0; /* parts of parts multiply */
    KTable t = glyph_data(f, g);
    if (!t.n) return 0;
    int nc = k_ts16(t, 0);
    if (nc > 0) return simple(t, nc, out, m);
    if (!nc) return 0;
    size_t at = 10;
    int flags, any = 0;
    do {
        flags = k_t16(t, at);
        int sub = k_t16(t, at + 2);
        at += 4;
        float dx = 0, dy = 0;
        if (flags & 1) {
            if (flags & 2) dx = (float)k_ts16(t, at), dy = (float)k_ts16(t, at + 2);
            at += 4;
        } else {
            if ((flags & 2) && at + 2 <= t.n) dx = (float)(int8_t)t.p[at], dy = (float)(int8_t)t.p[at + 1];
            at += 2;
        }
        KMat l = k_mat(1, 0, 0, 1, dx, dy);
        const float k = 1.0f / 16384;
        if (flags & 8) {
            l.a = l.d = (float)k_ts16(t, at) * k;
            at += 2;
        } else if (flags & 0x40) {
            l.a = (float)k_ts16(t, at) * k;
            l.d = (float)k_ts16(t, at + 2) * k;
            at += 4;
        } else if (flags & 0x80) {
            l.a = (float)k_ts16(t, at) * k;
            l.b = (float)k_ts16(t, at + 2) * k;
            l.c = (float)k_ts16(t, at + 4) * k;
            l.d = (float)k_ts16(t, at + 6) * k;
            at += 8;
        }
        any |= outline(f, sub, out, k_mat_mul(l, m), depth + 1, budget);
    } while ((flags & 0x20) && at < t.n);
    return any;
}

int k_glyf_outline(const KFont *f, int g, KPath *out) {
    float k = 1.0f / (float)f->sfnt->units;
    int budget = 500;
    return outline(f, g, out, k_mat(k, 0, 0, k, 0, 0), 0, &budget);
}
