/* Stroke to outline. Every segment, join and cap becomes its own polygon, all
 * wound the same way, so the non-zero rule gives their union. */
#include "kit/draw.h"

#include <math.h>

typedef struct Stroker {
    KPath *out;
    const KStroke *s;
    float r;        /* half width */
    int arc_steps;  /* segments for a half circle */
    KPt *line;      /* current polyline */
    int n, cap;
} Stroker;

static void polygon(KPath *out, const KPt *p, int n) {
    double area = 0;
    for (int i = 0; i < n; i++) {
        const KPt *a = &p[i], *b = &p[(i + 1) % n];
        area += (double)a->x * b->y - (double)b->x * a->y;
    }
    if (area == 0) return;
    for (int i = 0; i < n; i++) {
        const KPt *q = &p[area > 0 ? i : n - 1 - i];
        if (i) k_path_line(out, q->x, q->y);
        else k_path_move(out, q->x, q->y);
    }
    k_path_close(out);
}

static KPt offset(KPt p, float dx, float dy) {
    KPt q = {p.x + dx, p.y + dy};
    return q;
}

static int direction(KPt a, KPt b, KPt *d) {
    float dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy);
    if (!(l > 1e-6f)) return 0;
    d->x = dx / l;
    d->y = dy / l;
    return 1;
}

static void circle(Stroker *k, KPt c) {
    KPt p[128];
    int n = K_CLAMP(k->arc_steps * 2, 8, 128);
    for (int i = 0; i < n; i++) {
        double a = 2 * K_PI * i / n;
        p[i] = offset(c, (float)cos(a) * k->r, (float)sin(a) * k->r);
    }
    polygon(k->out, p, n);
}

static void segment(Stroker *k, KPt a, KPt b, KPt d) {
    float nx = -d.y * k->r, ny = d.x * k->r;
    KPt p[4] = {offset(a, nx, ny), offset(b, nx, ny), offset(b, -nx, -ny), offset(a, -nx, -ny)};
    polygon(k->out, p, 4);
}

static void join(Stroker *k, KPt p, KPt d0, KPt d1) {
    float cross = d0.x * d1.y - d0.y * d1.x, dot = d0.x * d1.x + d0.y * d1.y;
    if (fabsf(cross) < 1e-4f && dot > 0) return;
    if (k->s->join == K_JOIN_ROUND) {
        circle(k, p);
        return;
    }
    float side = cross > 0 ? -1.0f : 1.0f; /* the outer side of the turn */
    KPt a = offset(p, -d0.y * k->r * side, d0.x * k->r * side);
    KPt b = offset(p, -d1.y * k->r * side, d1.x * k->r * side);
    KPt q[4] = {p, a, b, b};
    int n = 3;
    if (k->s->join == K_JOIN_MITER) {
        float limit = k->s->miter > 0 ? k->s->miter : 10;
        float half = (1 + dot) / 2; /* cos^2 of half the turning angle */
        if (half > 1e-6f && 1 / half <= limit * limit) {
            KPt mid = {(a.x + b.x) / 2 - p.x, (a.y + b.y) / 2 - p.y};
            q[2] = offset(p, mid.x / half, mid.y / half);
            q[3] = b;
            n = 4;
        }
    }
    polygon(k->out, q, n);
}

static void cap(Stroker *k, KPt p, KPt d) { /* d points outwards */
    if (k->s->cap == K_CAP_ROUND) circle(k, p);
    else if (k->s->cap == K_CAP_SQUARE) segment(k, p, offset(p, d.x * k->r, d.y * k->r), d);
}

static void polyline(Stroker *k, const KPt *p, int n, int closed) {
    KPt first = {0, 0}, prev = {0, 0}, d;
    int have = 0;
    KPt from = p[0];
    for (int i = 1; i < n + closed; i++) {
        KPt to = p[i % n];
        if (!direction(from, to, &d)) continue;
        if (have) join(k, from, prev, d);
        else first = d;
        have = 1;
        segment(k, from, to, d);
        prev = d;
        from = to;
    }
    if (!have) { /* a dot: visible only with round or square caps */
        KPt right = {1, 0}, left = {-1, 0};
        cap(k, p[0], right);
        if (k->s->cap == K_CAP_SQUARE) cap(k, p[0], left);
        return;
    }
    if (closed) {
        join(k, from, prev, first);
    } else {
        KPt back = {-first.x, -first.y};
        cap(k, p[0], back);
        cap(k, from, prev);
    }
}

static void dashed(Stroker *k, int closed) {
    const KStroke *s = k->s;
    float total = 0;
    for (int i = 0; i < s->ndash; i++) total += fabsf(s->dash[i]);
    if (!(total > 1e-4f)) {
        polyline(k, k->line, k->n, closed);
        return;
    }
    if (s->ndash & 1) total *= 2;
    float phase = fmodf(s->phase, total);
    if (phase < 0) phase += total;
    int idx = 0;
    while (phase >= fabsf(s->dash[idx % s->ndash])) phase -= fabsf(s->dash[idx++ % s->ndash]);
    float left = fabsf(s->dash[idx % s->ndash]) - phase;
    KPt *seg = NULL;
    int n = 0, c = 0, budget = 200000;
    if (!(idx & 1)) K_PUSH(seg, n, c, k->line[0]);
    for (int i = 1; i < k->n + closed; i++) {
        KPt a = k->line[i - 1], b = k->line[i % k->n], d;
        if (!direction(a, b, &d)) continue;
        float len = hypotf(b.x - a.x, b.y - a.y), at = 0;
        while (len - at > left && budget-- > 0) {
            at += left;
            KPt q = offset(a, d.x * at, d.y * at);
            if (!(idx & 1)) {
                K_PUSH(seg, n, c, q);
                polyline(k, seg, n, 0);
                n = 0;
            } else {
                n = 0;
                K_PUSH(seg, n, c, q);
            }
            left = fabsf(s->dash[++idx % s->ndash]);
        }
        left -= len - at;
        if (!(idx & 1)) K_PUSH(seg, n, c, b);
    }
    if (n > 1) polyline(k, seg, n, 0);
    k_free(seg);
}

static void flush(Stroker *k, int closed) {
    if (k->n > 0) {
        if (closed && k->n > 1 && k->line[0].x == k->line[k->n - 1].x && k->line[0].y == k->line[k->n - 1].y) k->n--;
        if (k->s->dash && k->s->ndash > 0) dashed(k, closed);
        else if (k->n > 1 || closed || k->s->cap != K_CAP_BUTT) polyline(k, k->line, k->n, closed);
    }
    k->n = 0;
}

void k_path_stroke(KPath *out, const KPath *in, const KStroke *s, float scale) {
    Stroker k = {out, s, s->width / 2, 0, NULL, 0, 0};
    k.arc_steps = (int)K_CLAMP(sqrtf(K_MAX(k.r * scale, 0.1f)) * 5, 4, 64);
    const KPt *p = in->pts;
    KPt start = {0, 0};
    for (int i = 0; i < in->nverbs; i++) {
        switch (in->verbs[i]) {
        case K_MOVE:
            flush(&k, 0);
            start = *p++;
            K_PUSH(k.line, k.n, k.cap, start);
            break;
        case K_LINE:
            if (!k.n) K_PUSH(k.line, k.n, k.cap, start);
            K_PUSH(k.line, k.n, k.cap, *p);
            p++;
            break;
        case K_CUBIC: {
            if (!k.n) K_PUSH(k.line, k.n, k.cap, start);
            KPt a = k.line[k.n - 1];
            float len = hypotf(p[0].x - a.x, p[0].y - a.y) + hypotf(p[1].x - p[0].x, p[1].y - p[0].y) +
                        hypotf(p[2].x - p[1].x, p[2].y - p[1].y);
            /* the outer edge of a wide stroke is longer than the curve */
            int n = (int)K_CLAMP(sqrtf((len + k.r * 4) * scale) * 1.2f, 4, 200);
            for (int j = 1; j <= n; j++) {
                float t = (float)j / (float)n, u = 1 - t;
                float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
                KPt q = {w0 * a.x + w1 * p[0].x + w2 * p[1].x + w3 * p[2].x,
                         w0 * a.y + w1 * p[0].y + w2 * p[1].y + w3 * p[2].y};
                K_PUSH(k.line, k.n, k.cap, q);
            }
            p += 3;
            break;
        }
        case K_CLOSE: flush(&k, 1); break;
        }
    }
    flush(&k, 0);
    k_free(k.line);
}
