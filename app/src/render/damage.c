/*
 * Works out what has to be drawn.
 *
 * The window is divided into cells. Each cell gets a hash of everything that
 * touches it, in order; cells whose hash is the same as in the previous frame
 * look the same, so only the others are redrawn.
 */
#include "render/gfx.h"

#include <math.h>

#define CELL 48
#define MAX_COVERS 24

static u64 *now, *before;
static int cols, rows;

static KRect visible(const GfxQuad *q) {
    float grow = q->kind == QUAD_SHADOW ? q->blur : 0;
    KRect r;
    r.x0 = (int)floorf(K_MAX(q->x - grow, q->clip[0]));
    r.y0 = (int)floorf(K_MAX(q->y - grow, q->clip[1]));
    r.x1 = (int)ceilf(K_MIN(q->x + q->w + grow, q->clip[2]));
    r.y1 = (int)ceilf(K_MIN(q->y + q->h + grow, q->clip[3]));
    return r;
}

/* Walks from front to back dropping quads that are off their clip or entirely
 * behind an opaque one. */
int damage_cull(GfxFrame *f) {
    KRect cover[MAX_COVERS];
    int covers = 0, w = f->n;
    for (int i = f->n - 1; i >= 0; i--) {
        const GfxQuad *q = &f->quads[i];
        KRect r = visible(q);
        int hidden = r.x0 >= r.x1 || r.y0 >= r.y1 || !(q->color >> 24);
        for (int k = 0; k < covers && !hidden; k++)
            hidden = r.x0 >= cover[k].x0 && r.y0 >= cover[k].y0 && r.x1 <= cover[k].x1 && r.y1 <= cover[k].y1;
        if (hidden) continue;
        w--;
        f->quads[w] = *q;
        f->textures[w] = f->textures[i];
        int opaque = q->color >> 24 == 255 && (q->kind == QUAD_RECT || (q->kind == QUAD_IMAGE && f->textures[w]->opaque));
        if (!opaque || covers == MAX_COVERS) continue;
        /* the solid part of a rounded rectangle is what lies inside its corners */
        int in = (int)ceilf(q->radius * 0.3f);
        KRect c;
        c.x0 = (int)ceilf(K_MAX(q->x, q->clip[0])) + in;
        c.y0 = (int)ceilf(K_MAX(q->y, q->clip[1])) + in;
        c.x1 = (int)floorf(K_MIN(q->x + q->w, q->clip[2])) - in;
        c.y1 = (int)floorf(K_MIN(q->y + q->h, q->clip[3])) - in;
        if (c.x1 - c.x0 > 40 && c.y1 - c.y0 > 16) cover[covers++] = c;
    }
    int n = f->n - w;
    memmove(f->quads, f->quads + w, (size_t)n * sizeof(*f->quads));
    memmove(f->textures, f->textures + w, (size_t)n * sizeof(*f->textures));
    f->n = n;
    return n;
}

int damage_compute(GfxFrame *f, int w, int h, int everything, KRect *out, int max) {
    int nc = (w + CELL - 1) / CELL, nr = (h + CELL - 1) / CELL;
    size_t bytes = (size_t)nc * (size_t)nr * sizeof(u64);
    if (nc != cols || nr != rows || !now) {
        k_free(now);
        k_free(before);
        now = k_alloc(bytes);
        before = k_alloc(bytes);
        cols = nc;
        rows = nr;
        everything = 1;
    }
    for (int i = 0; i < nc * nr; i++) now[i] = f->clear;
    for (int i = 0; i < f->n; i++) {
        const GfxTexture *t = f->textures[i];
        u64 seed = t ? (u64)t->id << 32 | t->version : 0, q = k_hash(&f->quads[i], sizeof(GfxQuad), seed);
        KRect r = visible(&f->quads[i]);
        int x0 = K_MAX(r.x0, 0) / CELL, x1 = (K_MIN(r.x1, w) - 1) / CELL;
        int y0 = K_MAX(r.y0, 0) / CELL, y1 = (K_MIN(r.y1, h) - 1) / CELL;
        for (int y = y0; y <= y1 && r.y1 > 0; y++)
            for (int x = x0; x <= x1 && r.x1 > 0; x++) {
                u64 *c = &now[y * nc + x];
                *c = (*c ^ q) * 0x9E3779B97F4A7C15ull;
                *c ^= *c >> 29;
            }
    }
    int n = 0;
    KRect full = {0, 0, w, h};
    if (everything) {
        out[n++] = full;
    } else {
        for (int y = 0; y < nr; y++) {
            for (int x = 0; x < nc; x++) {
                if (now[y * nc + x] == before[y * nc + x]) continue;
                int x1 = x + 1;
                while (x1 < nc && now[y * nc + x1] != before[y * nc + x1]) x1++;
                /* extend the rectangle above when it spans the same columns */
                int joined = 0;
                for (int k = 0; k < n && !joined; k++)
                    if (out[k].x0 == x * CELL && out[k].x1 == K_MIN(x1 * CELL, w) && out[k].y1 == y * CELL) {
                        out[k].y1 = K_MIN((y + 1) * CELL, h);
                        joined = 1;
                    }
                if (!joined) {
                    KRect r = {x * CELL, y * CELL, K_MIN(x1 * CELL, w), K_MIN((y + 1) * CELL, h)};
                    if (n == max) { /* too scattered: merge into the last one */
                        KRect *l = &out[n - 1];
                        l->x0 = K_MIN(l->x0, r.x0), l->y0 = K_MIN(l->y0, r.y0);
                        l->x1 = K_MAX(l->x1, r.x1), l->y1 = K_MAX(l->y1, r.y1);
                    } else {
                        out[n++] = r;
                    }
                }
                x = x1;
            }
        }
    }
    u64 *t = now;
    now = before;
    before = t;
    return n;
}
