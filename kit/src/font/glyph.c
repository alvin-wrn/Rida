/* Drawing glyphs, with a process-wide cache of small upright ones. */
#include "kit/font.h"

#include <math.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define SHARDS 16
#define SLOTS 512       /* per shard */
#define MAX_SIZE 64.0f  /* pixels per em */
#define SUBPIXELS 4

typedef struct Glyph {
    u32 font;
    int glyph;
    float ax, by; /* scale, y includes the flip */
    int sub;
    volatile LONG refs;
    int x, y, w, h; /* offset from the pen */
    u8 cov[];
} Glyph;

static struct Shard {
    SRWLOCK lock;
    Glyph *slot[SLOTS];
} shards[SHARDS]; /* SRWLOCK_INIT is all zeroes */

static void release(Glyph *g) {
    if (!InterlockedDecrement(&g->refs)) k_free(g);
}

static Glyph *make(const KFont *f, int glyph, float ax, float by, int sub) {
    KPath p = {0};
    float b[4] = {0, 0, 0, 0};
    KMat m = k_mat(ax, 0, 0, by, (float)sub / SUBPIXELS, 0);
    int x0 = 0, y0 = 0, w = 0, h = 0;
    k_font_outline(f, glyph, &p);
    if (k_path_bounds(&p, b)) {
        KPt u = k_mat_apply(m, b[0], b[1]), v = k_mat_apply(m, b[2], b[3]);
        x0 = (int)floorf(K_MIN(u.x, v.x));
        y0 = (int)floorf(K_MIN(u.y, v.y));
        w = K_CLAMP((int)ceilf(K_MAX(u.x, v.x)) - x0, 0, 1024);
        h = K_CLAMP((int)ceilf(K_MAX(u.y, v.y)) - y0, 0, 1024);
    }
    Glyph *g = k_alloc(sizeof(*g) + (size_t)w * (size_t)h);
    g->font = f->id;
    g->glyph = glyph;
    g->ax = ax;
    g->by = by;
    g->sub = sub;
    g->refs = 1;
    g->x = x0;
    g->y = y0;
    g->w = w;
    g->h = h;
    if (w && h) {
        m.e -= (float)x0;
        m.f -= (float)y0;
        k_raster_alpha(&p, m, 0, g->cov, w, h, w);
    }
    k_path_free(&p);
    return g;
}

/* The caller releases the result. */
static Glyph *lookup(const KFont *f, int glyph, float ax, float by, int sub) {
    struct { u32 font; int glyph; float ax, by; int sub; } key = {f->id, glyph, ax, by, sub};
    u64 h = k_hash(&key, sizeof(key), 0);
    struct Shard *s = &shards[h % SHARDS];
    Glyph **slot = &s->slot[(h >> 8) % SLOTS];
    AcquireSRWLockShared(&s->lock);
    Glyph *g = *slot;
    if (g && g->font == f->id && g->glyph == glyph && g->ax == ax && g->by == by && g->sub == sub) {
        InterlockedIncrement(&g->refs);
        ReleaseSRWLockShared(&s->lock);
        return g;
    }
    ReleaseSRWLockShared(&s->lock);
    g = make(f, glyph, ax, by, sub);
    InterlockedIncrement(&g->refs);
    AcquireSRWLockExclusive(&s->lock);
    Glyph *old = *slot;
    *slot = g;
    ReleaseSRWLockExclusive(&s->lock);
    if (old) release(old);
    return g;
}

void k_canvas_glyph(KCanvas *c, const KFont *f, int glyph, KMat m, const KPaint *paint) {
    if (m.b == 0 && m.c == 0 && fabsf(m.d) <= MAX_SIZE && fabsf(m.a) <= MAX_SIZE && m.a != 0 && m.d != 0 &&
        fabsf(m.e) < 1e6f && fabsf(m.f) < 1e6f) {
        /* quarter-pixel positions horizontally, whole pixels vertically */
        float x = floorf(m.e * SUBPIXELS + 0.5f) / SUBPIXELS;
        int px = (int)floorf(x), sub = (int)((x - (float)px) * SUBPIXELS + 0.5f), py = (int)floorf(m.f + 0.5f);
        Glyph *g = lookup(f, glyph, m.a, m.d, sub);
        int x0 = K_MAX(px + g->x, c->clip.x0), x1 = K_MIN(px + g->x + g->w, c->clip.x1);
        int y0 = K_MAX(py + g->y, c->clip.y0), y1 = K_MIN(py + g->y + g->h, c->clip.y1);
        if (x0 < x1 && y0 < y1) {
            if (!paint->shader && !c->mask) {
                u32 a = (u32)(K_CLAMP(paint->alpha, 0.0f, 1.0f) * 255 + 0.5f);
                for (int y = y0; y < y1; y++)
                    k_blend_row(c->px + (ptrdiff_t)(y - c->area.y0) * c->stride + (x0 - c->area.x0), NULL,
                                k_premul(paint->color), g->cov + (y - py - g->y) * g->w + (x0 - px - g->x), NULL, x1 - x0, a,
                                paint->blend);
                release(g);
                return;
            }
        } else {
            release(g);
            return;
        }
        release(g);
    }
    KPath p = {0};
    if (k_font_outline(f, glyph, &p)) k_canvas_fill_path(c, &p, m, 0, paint);
    k_path_free(&p);
}
