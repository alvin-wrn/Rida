#include "kit/draw.h"

#include <math.h>

int k_mat_invert(KMat m, KMat *o) {
    double det = (double)m.a * m.d - (double)m.b * m.c;
    if (fabs(det) < 1e-20 || det != det) return 0;
    double k = 1 / det;
    o->a = (float)(m.d * k);
    o->b = (float)(-m.b * k);
    o->c = (float)(-m.c * k);
    o->d = (float)(m.a * k);
    o->e = (float)(((double)m.c * m.f - (double)m.d * m.e) * k);
    o->f = (float)(((double)m.b * m.e - (double)m.a * m.f) * k);
    return 1;
}

float k_mat_scale(KMat m) { return sqrtf(fabsf(m.a * m.d - m.b * m.c)); }

void k_path_reset(KPath *p) { p->nverbs = p->npts = 0; }

void k_path_free(KPath *p) {
    k_free(p->verbs);
    k_free(p->pts);
    memset(p, 0, sizeof(*p));
}

static void verb(KPath *p, KVerb v) { K_PUSH(p->verbs, p->nverbs, p->cverbs, (u8)v); }

static void point(KPath *p, float x, float y) {
    KPt q = {x, y};
    K_PUSH(p->pts, p->npts, p->cpts, q);
}

void k_path_move(KPath *p, float x, float y) {
    verb(p, K_MOVE);
    point(p, x, y);
}

void k_path_line(KPath *p, float x, float y) {
    if (!p->nverbs) {
        k_path_move(p, x, y);
        return;
    }
    verb(p, K_LINE);
    point(p, x, y);
}

void k_path_cubic(KPath *p, float x1, float y1, float x2, float y2, float x, float y) {
    if (!p->nverbs) k_path_move(p, x1, y1);
    verb(p, K_CUBIC);
    point(p, x1, y1);
    point(p, x2, y2);
    point(p, x, y);
}

void k_path_quad(KPath *p, float x1, float y1, float x, float y) {
    if (!p->npts) k_path_move(p, x1, y1);
    KPt c = p->pts[p->npts - 1];
    k_path_cubic(p, c.x + (x1 - c.x) * 2 / 3, c.y + (y1 - c.y) * 2 / 3, x + (x1 - x) * 2 / 3, y + (y1 - y) * 2 / 3, x, y);
}

void k_path_close(KPath *p) {
    if (p->nverbs && p->verbs[p->nverbs - 1] != K_CLOSE) verb(p, K_CLOSE);
}

void k_path_rect(KPath *p, float x, float y, float w, float h) {
    k_path_move(p, x, y);
    k_path_line(p, x + w, y);
    k_path_line(p, x + w, y + h);
    k_path_line(p, x, y + h);
    k_path_close(p);
}

#define KAPPA 0.55228475f

void k_path_round_rect(KPath *p, float x, float y, float w, float h, const float rx[4], const float ry[4]) {
    const float k = 1 - KAPPA;
    float r = x + w, b = y + h;
    k_path_move(p, x + rx[0], y);
    k_path_line(p, r - rx[1], y);
    if (rx[1] > 0) k_path_cubic(p, r - rx[1] * k, y, r, y + ry[1] * k, r, y + ry[1]);
    k_path_line(p, r, b - ry[2]);
    if (rx[2] > 0) k_path_cubic(p, r, b - ry[2] * k, r - rx[2] * k, b, r - rx[2], b);
    k_path_line(p, x + rx[3], b);
    if (rx[3] > 0) k_path_cubic(p, x + rx[3] * k, b, x, b - ry[3] * k, x, b - ry[3]);
    k_path_line(p, x, y + ry[0]);
    if (rx[0] > 0) k_path_cubic(p, x, y + ry[0] * k, x + rx[0] * k, y, x + rx[0], y);
    k_path_close(p);
}

void k_path_ellipse(KPath *p, float cx, float cy, float rx, float ry) {
    float kx = rx * KAPPA, ky = ry * KAPPA;
    k_path_move(p, cx + rx, cy);
    k_path_cubic(p, cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    k_path_cubic(p, cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    k_path_cubic(p, cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    k_path_cubic(p, cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    k_path_close(p);
}

void k_path_append(KPath *dst, const KPath *src, KMat m) {
    for (int i = 0; i < src->nverbs; i++) verb(dst, (KVerb)src->verbs[i]);
    for (int i = 0; i < src->npts; i++) {
        KPt q = k_mat_apply(m, src->pts[i].x, src->pts[i].y);
        point(dst, q.x, q.y);
    }
}

int k_path_bounds(const KPath *p, float o[4]) {
    o[0] = o[1] = o[2] = o[3] = 0;
    if (!p->npts) return 0;
    o[0] = o[2] = p->pts[0].x;
    o[1] = o[3] = p->pts[0].y;
    for (int i = 1; i < p->npts; i++) {
        o[0] = K_MIN(o[0], p->pts[i].x);
        o[1] = K_MIN(o[1], p->pts[i].y);
        o[2] = K_MAX(o[2], p->pts[i].x);
        o[3] = K_MAX(o[3], p->pts[i].y);
    }
    return 1;
}
