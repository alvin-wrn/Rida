/* Geometry of the strokes. No state, no app. */
#include "draw.h"

#include <math.h>

static float length(RidaPoint a, RidaPoint b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

void shape_box(Item *it) {
    it->box[0] = it->box[1] = 1e30f;
    it->box[2] = it->box[3] = -1e30f;
    for (int i = 0; i < it->n; i++) {
        it->box[0] = K_MIN(it->box[0], it->pts[i].x), it->box[1] = K_MIN(it->box[1], it->pts[i].y);
        it->box[2] = K_MAX(it->box[2], it->pts[i].x), it->box[3] = K_MAX(it->box[3], it->pts[i].y);
    }
}

static void put(Item *it, float x, float y) {
    RidaPoint p = {x, y, 1};
    it->pts[it->n++] = p;
}

/* `regular`: a square, a circle, a line at a round angle. */
void shape_make(Item *it, Tool kind, float x0, float y0, float x1, float y1, int regular) {
    float dx = x1 - x0, dy = y1 - y0;
    if (regular && (kind == LINE || kind == ARROW)) {
        float a = roundf(atan2f(dy, dx) / ((float)K_PI / 12)) * ((float)K_PI / 12), d = dx * cosf(a) + dy * sinf(a);
        x1 = x0 + d * cosf(a), y1 = y0 + d * sinf(a);
    } else if (regular) {
        float d = K_MAX(fabsf(dx), fabsf(dy));
        x1 = x0 + (dx < 0 ? -d : d), y1 = y0 + (dy < 0 ? -d : d);
    }
    it->pts = k_realloc(it->pts, 40 * sizeof(RidaPoint));
    it->n = 0;
    it->flags = 0;
    if (kind == LINE || kind == ARROW || kind == NOTE) {
        put(it, x0, y0), put(it, x1, y1);
        float d = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
        if (kind == ARROW && d > 0.5f) { /* the head, in the same stroke so that it is not darker */
            float ux = (x1 - x0) / d, uy = (y1 - y0) / d, h = K_MIN(K_MAX(it->width * 3.2f, 9), d * 0.6f);
            put(it, x1 - h * (ux * 0.87f - uy * 0.5f), y1 - h * (uy * 0.87f + ux * 0.5f));
            put(it, x1, y1);
            put(it, x1 - h * (ux * 0.87f + uy * 0.5f), y1 - h * (uy * 0.87f - ux * 0.5f));
        }
    } else if (kind == BOX) {
        put(it, x0, y0), put(it, x1, y0), put(it, x1, y1), put(it, x0, y1);
        it->flags = RIDA_STROKE_CLOSED;
    } else {
        for (int i = 0; i < 32; i++) {
            float a = (float)i * (float)K_PI / 16;
            put(it, (x0 + x1) / 2 + (x1 - x0) / 2 * cosf(a), (y0 + y1) / 2 + (y1 - y0) / 2 * sinf(a));
        }
        it->flags = RIDA_STROKE_CLOSED | RIDA_STROKE_SMOOTH;
    }
    shape_box(it);
}

/* ---- fewer points ---- */

static float off_line(RidaPoint p, RidaPoint a, RidaPoint b) {
    float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    float t = len2 > 0 ? K_CLAMP(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0, 1) : 0;
    RidaPoint q = {a.x + t * dx, a.y + t * dy, 1};
    return length(p, q);
}

/* Douglas-Peucker with its own stack: a scribble may have many thousands. */
void shape_simplify(Item *it, float tolerance) {
    if (it->n < 3) return;
    u8 *keep = k_alloc((size_t)it->n);
    int *stack = k_alloc((size_t)it->n * 2 * sizeof(int)), top = 0, n = 0;
    keep[0] = keep[it->n - 1] = 1;
    stack[top++] = 0, stack[top++] = it->n - 1;
    while (top) {
        int b = stack[--top], a = stack[--top], far = -1;
        float worst = tolerance;
        for (int i = a + 1; i < b; i++) {
            float d = off_line(it->pts[i], it->pts[a], it->pts[b]);
            if (d > worst) worst = d, far = i;
        }
        if (far < 0) continue;
        keep[far] = 1;
        stack[top++] = a, stack[top++] = far;
        stack[top++] = far, stack[top++] = b;
    }
    for (int i = 0; i < it->n; i++)
        if (keep[i]) it->pts[n++] = it->pts[i];
    it->n = n;
    k_free(keep);
    k_free(stack);
}

/* ---- the eraser ---- */

/* Shortest distance between two segments. */
static float apart(RidaPoint a, RidaPoint b, RidaPoint c, RidaPoint d) {
    float rx = b.x - a.x, ry = b.y - a.y, sx = d.x - c.x, sy = d.y - c.y, k = rx * sy - ry * sx;
    if (fabsf(k) > 1e-9f) {
        float t = ((c.x - a.x) * sy - (c.y - a.y) * sx) / k, u = ((c.x - a.x) * ry - (c.y - a.y) * rx) / k;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1) return 0;
    }
    float m = K_MIN(off_line(a, c, d), off_line(b, c, d)), n = K_MIN(off_line(c, a, b), off_line(d, a, b));
    return K_MIN(m, n);
}

static int near_box(const Item *it, float ax, float ay, float bx, float by, float r) {
    float slack = it->flags & RIDA_STROKE_SMOOTH ? K_MIN(K_MAX(it->box[2] - it->box[0], it->box[3] - it->box[1]) * 0.15f, 40) : 0;
    r += slack;
    return K_MAX(ax, bx) + r >= it->box[0] && K_MIN(ax, bx) - r <= it->box[2] && K_MAX(ay, by) + r >= it->box[1] && K_MIN(ay, by) - r <= it->box[3];
}

static RidaPoint at(const Item *it, int i) {
    int closed = (it->flags & RIDA_STROKE_CLOSED) && it->n > 2;
    return it->pts[closed ? (i + it->n) % it->n : K_CLAMP(i, 0, it->n - 1)];
}

/* The same curve the reader draws: see RIDA_STROKE_SMOOTH. */
static RidaPoint along(const Item *it, int i, float t) {
    RidaPoint z = at(it, i - 1), a = at(it, i), b = at(it, i + 1), c = at(it, i + 2), p;
    float len = length(a, b), u = 1 - t;
    p.w = a.w * u + b.w * t;
    p.x = a.x * u + b.x * t, p.y = a.y * u + b.y * t;
    if (!(it->flags & RIDA_STROKE_SMOOTH) || it->n < 3 || len < 1e-4f) return p;
    float d1 = length(z, a), d2 = length(b, c), t0x = (b.x - a.x) / len, t0y = (b.y - a.y) / len, t1x = t0x, t1y = t0y;
    if (d1 > 1e-4f) t0x = ((a.x - z.x) / d1 * len + (b.x - a.x) / len * d1) / (d1 + len), t0y = ((a.y - z.y) / d1 * len + (b.y - a.y) / len * d1) / (d1 + len);
    if (d2 > 1e-4f) t1x = ((b.x - a.x) / len * d2 + (c.x - b.x) / d2 * len) / (len + d2), t1y = ((b.y - a.y) / len * d2 + (c.y - b.y) / d2 * len) / (len + d2);
    float h0 = (1 + 2 * t) * u * u, h1 = t * u * u * len, h2 = t * t * (3 - 2 * t), h3 = -t * t * u * len;
    p.x = a.x * h0 + t0x * h1 + b.x * h2 + t1x * h3;
    p.y = a.y * h0 + t0y * h1 + b.y * h2 + t1y * h3;
    return p;
}

int shape_touched(const Item *it, float ax, float ay, float bx, float by, float radius) {
    RidaPoint a = {ax, ay, 1}, b = {bx, by, 1};
    float r = radius + it->width / 2;
    int closed = (it->flags & RIDA_STROKE_CLOSED) && it->n > 2;
    if (!near_box(it, ax, ay, bx, by, r)) return 0;
    if (it->n == 1) return off_line(it->pts[0], a, b) <= r;
    for (int i = 0; i < (closed ? it->n : it->n - 1); i++) {
        RidaPoint p = at(it, i), q = at(it, i + 1);
        int steps = it->flags & RIDA_STROKE_SMOOTH ? K_CLAMP((int)(length(p, q) / 6) + 1, 1, 16) : 1;
        for (int k = 1; k <= steps; k++) {
            q = along(it, i, (float)k / (float)steps);
            if (apart(p, q, a, b) <= r) return 1;
            p = q;
        }
    }
    return 0;
}

int shape_rub(const Item *it, float ax, float ay, float bx, float by, float radius, Piece *out, int max) {
    RidaPoint a = {ax, ay, 1}, b = {bx, by, 1}, *v = NULL;
    float r = radius + it->width * 0.3f, step = K_MAX(radius / 5, 0.4f);
    int n = 0, cap = 0, pieces = 0, closed = (it->flags & RIDA_STROKE_CLOSED) && it->n > 2;
    if (it->n == 1) return 0; /* a dot goes whole */
    /* points all along where it is touched, and only there */
    for (int i = 0; i < (closed ? it->n : it->n - 1); i++) {
        RidaPoint p = at(it, i), q = at(it, i + 1);
        K_PUSH(v, n, cap, p);
        float len = length(p, q);
        if (apart(p, q, a, b) > r + len / 2 + step) continue;
        int steps = K_CLAMP((int)(len / step) + 1, 1, 4000);
        for (int k = 1; k < steps; k++) {
            RidaPoint m = along(it, i, (float)k / (float)steps);
            K_PUSH(v, n, cap, m);
        }
    }
    RidaPoint last = at(it, closed ? 0 : it->n - 1);
    K_PUSH(v, n, cap, last);
    int start_kept = off_line(v[0], a, b) > r;
    for (int i = 0; i < n;) {
        if (off_line(v[i], a, b) <= r) {
            i++;
            continue;
        }
        int from = i;
        while (i < n && off_line(v[i], a, b) > r) i++;
        if (i - from < 2 || pieces == max) continue;
        Piece p = {k_alloc((size_t)(i - from) * sizeof(RidaPoint)), i - from};
        memcpy(p.pts, v + from, (size_t)p.n * sizeof(RidaPoint));
        out[pieces++] = p;
    }
    /* in a closed shape the first piece goes on where the last one ends */
    if (closed && start_kept && pieces > 1) {
        Piece *f = &out[0], *z = &out[pieces - 1];
        z->pts = k_realloc(z->pts, (size_t)(z->n + f->n) * sizeof(RidaPoint));
        memcpy(z->pts + z->n, f->pts + 1, (size_t)(f->n - 1) * sizeof(RidaPoint));
        z->n += f->n - 1;
        k_free(f->pts);
        *f = *z;
        pieces--;
    }
    k_free(v);
    return pieces;
}
