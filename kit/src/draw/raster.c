/* Scan converter: exact horizontal coverage on several sub-scanlines per pixel
 * row, with a real winding count, so overlaps and both fill rules are right. */
#include "kit/draw.h"

#include <math.h>
#include <stdlib.h>

typedef struct Edge {
    float x0, y0, x1, y1; /* y in sub-scanlines, y0 < y1 */
    float x, dx;          /* at the current sub-scanline */
    int first, last;      /* sub-scanlines [first, last) */
    int dir;
} Edge;

typedef struct Edges {
    Edge *v;
    int n, cap;
    float sub;            /* sub-scanlines per pixel */
    int top, bottom;      /* in sub-scanlines, clip */
} Edges;

static void add_line(Edges *e, KPt a, KPt b) {
    float ay = a.y * e->sub, by = b.y * e->sub;
    int dir = 1;
    if (!(ay == ay && by == by && a.x == a.x && b.x == b.x) || ay == by) return;
    if (ay > by) {
        float t = ay;
        ay = by;
        by = t;
        KPt q = a;
        a = b;
        b = q;
        dir = -1;
    }
    if (by <= (float)e->top || ay >= (float)e->bottom) return;
    Edge g;
    /* a sub-scanline s samples at s + 0.5 */
    g.first = ay < (float)e->top ? e->top : (int)ceilf(ay - 0.5f);
    g.last = by > (float)e->bottom ? e->bottom : (int)ceilf(by - 0.5f);
    if (g.first >= g.last) return;
    g.dx = (b.x - a.x) / (by - ay);
    g.x = a.x + g.dx * ((float)g.first + 0.5f - ay);
    g.dir = dir;
    g.x0 = a.x;
    g.y0 = ay;
    g.x1 = b.x;
    g.y1 = by;
    K_PUSH(e->v, e->n, e->cap, g);
}

static void flatten(Edges *e, const KPath *p, KMat m) {
    const KPt *q = p->pts;
    KPt start = {0, 0}, cur = {0, 0};
    for (int i = 0; i < p->nverbs; i++) {
        switch (p->verbs[i]) {
        case K_MOVE:
            add_line(e, cur, start);
            start = cur = k_mat_apply(m, q->x, q->y);
            q++;
            break;
        case K_LINE: {
            KPt t = k_mat_apply(m, q->x, q->y);
            add_line(e, cur, t);
            cur = t;
            q++;
            break;
        }
        case K_CUBIC: {
            KPt a = cur, b = k_mat_apply(m, q[0].x, q[0].y), c = k_mat_apply(m, q[1].x, q[1].y),
                d = k_mat_apply(m, q[2].x, q[2].y);
            q += 3;
            float ymin = K_MIN(K_MIN(a.y, b.y), K_MIN(c.y, d.y)) * e->sub;
            float ymax = K_MAX(K_MAX(a.y, b.y), K_MAX(c.y, d.y)) * e->sub;
            if (ymax > (float)e->top && ymin < (float)e->bottom) {
                /* second differences bound the distance to the chord */
                float ddx = K_MAX(fabsf(a.x - 2 * b.x + c.x), fabsf(b.x - 2 * c.x + d.x));
                float ddy = K_MAX(fabsf(a.y - 2 * b.y + c.y), fabsf(b.y - 2 * c.y + d.y));
                float want = sqrtf((ddx + ddy) * 0.75f / 0.08f);
                int n = want < 200 ? (int)want + 1 : 200;
                for (int j = 1; j < n; j++) {
                    float t = (float)j / (float)n, u = 1 - t;
                    float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
                    KPt r = {w0 * a.x + w1 * b.x + w2 * c.x + w3 * d.x, w0 * a.y + w1 * b.y + w2 * c.y + w3 * d.y};
                    add_line(e, cur, r);
                    cur = r;
                }
                add_line(e, cur, d);
            }
            cur = d;
            break;
        }
        case K_CLOSE:
            add_line(e, cur, start);
            cur = start;
            break;
        }
    }
    add_line(e, cur, start);
}

static int by_first(const void *a, const void *b) {
    int x = ((const Edge *)a)->first, y = ((const Edge *)b)->first;
    return (x > y) - (x < y);
}

typedef struct Row {
    i32 *acc; /* difference array, 256 = one fully covered sub-scanline */
    int x0, x1;
    int lo, hi;
} Row;

static void span(Row *r, float a, float b) {
    float fx0 = (float)r->x0, fx1 = (float)r->x1;
    if (a < fx0) a = fx0;
    if (b > fx1) b = fx1;
    if (!(b > a)) return;
    int ia = (int)((a - fx0) * 256), ib = (int)((b - fx0) * 256);
    int pa = ia >> 8, pb = ib >> 8, fa = ia & 255, fb = ib & 255;
    i32 *d = r->acc;
    /* coverage of pixel i is the running sum of d[0..i] */
    if (pa == pb) {
        int c = fb - fa;
        d[pa] += c;
        d[pa + 1] -= c;
    } else {
        d[pa] += 256 - fa;
        d[pa + 1] += fa;
        d[pb] -= 256 - fb;
        d[pb + 1] -= fb;
    }
    if (pa < r->lo) r->lo = pa;
    if (pb + 1 > r->hi) r->hi = pb + 1;
}

void k_raster_path(const KPath *p, KMat m, int evenodd, KRect clip, KRowFn row, void *ctx) {
    if (!p->npts || clip.x0 >= clip.x1 || clip.y0 >= clip.y1) return;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < p->npts; i++) {
        KPt q = k_mat_apply(m, p->pts[i].x, p->pts[i].y);
        x0 = K_MIN(x0, q.x);
        x1 = K_MAX(x1, q.x);
        y0 = K_MIN(y0, q.y);
        y1 = K_MAX(y1, q.y);
    }
    if (!(x1 >= (float)clip.x0 && x0 <= (float)clip.x1 && y1 >= (float)clip.y0 && y0 <= (float)clip.y1)) return;
    if (y0 > (float)clip.y0) clip.y0 = (int)floorf(y0);
    if (y1 < (float)clip.y1) clip.y1 = (int)ceilf(y1);
    if (x0 > (float)clip.x0) clip.x0 = (int)floorf(x0);
    if (x1 < (float)clip.x1) clip.x1 = (int)ceilf(x1);
    if (clip.x0 >= clip.x1 || clip.y0 >= clip.y1) return;

    int sub = y1 - y0 < 80 ? 16 : 8;
    Edges e = {NULL, 0, 0, (float)sub, clip.y0 * sub, clip.y1 * sub};
    flatten(&e, p, m);
    if (!e.n) {
        k_free(e.v);
        return;
    }
    qsort(e.v, (size_t)e.n, sizeof(Edge), by_first);

    int width = clip.x1 - clip.x0;
    Row r = {k_alloc(((size_t)width + 3) * sizeof(i32)), clip.x0, clip.x1, width, 0};
    u8 *cov = k_alloc((size_t)width + 2);
    Edge **act = NULL;
    int nact = 0, cact = 0, next = 0;
    for (int y = K_MAX(clip.y0, (int)floorf((float)e.v[0].first / (float)sub)); y < clip.y1; y++) {
        if (!nact) {
            if (next == e.n) break;
            y = K_MAX(y, (int)floorf((float)e.v[next].first / (float)sub));
            if (y >= clip.y1) break;
        }
        for (int s = y * sub; s < (y + 1) * sub; s++) {
            while (next < e.n && e.v[next].first <= s) {
                K_PUSH(act, nact, cact, &e.v[next]);
                next++;
            }
            int k = 0;
            for (int i = 0; i < nact; i++)
                if (act[i]->last > s) act[k++] = act[i];
            nact = k;
            /* nearly sorted from the previous line, so insertion sort is O(n) */
            for (int i = 1; i < nact; i++) {
                Edge *t = act[i];
                int j = i;
                for (; j > 0 && act[j - 1]->x > t->x; j--) act[j] = act[j - 1];
                act[j] = t;
            }
            int wind = 0;
            float from = 0;
            for (int i = 0; i < nact; i++) {
                int was = evenodd ? wind & 1 : wind != 0;
                wind += act[i]->dir;
                int is = evenodd ? wind & 1 : wind != 0;
                if (!was && is) from = act[i]->x;
                else if (was && !is) span(&r, from, act[i]->x);
                act[i]->x += act[i]->dx;
            }
        }
        if (r.hi > r.lo) {
            int hi = K_MIN(r.hi, width), sum = 0, full = 256 * sub;
            for (int i = r.lo; i < hi; i++) {
                sum += r.acc[i];
                cov[i] = (u8)K_CLAMP((sum * 255 + full / 2) / full, 0, 255);
            }
            memset(r.acc + r.lo, 0, (size_t)(K_MIN(r.hi, width) + 2 - r.lo) * sizeof(i32));
            row(ctx, y, clip.x0 + r.lo, clip.x0 + hi, cov + r.lo);
            r.lo = width;
            r.hi = 0;
        }
    }
    k_free(act);
    k_free(cov);
    k_free(r.acc);
    k_free(e.v);
}

typedef struct AlphaDst { u8 *px; int stride; } AlphaDst;

static void alpha_row(void *ctx, int y, int x0, int x1, const u8 *cov) {
    AlphaDst *d = ctx;
    memcpy(d->px + y * d->stride + x0, cov, (size_t)(x1 - x0));
}

void k_raster_alpha(const KPath *p, KMat m, int evenodd, u8 *dst, int w, int h, int stride) {
    AlphaDst d = {dst, stride};
    KRect clip = {0, 0, w, h};
    k_raster_path(p, m, evenodd, clip, alpha_row, &d);
}
