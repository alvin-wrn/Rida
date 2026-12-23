#include "render/ink.h"

#include "core/jobs.h"

#include <math.h>

#define SIZE 256
#define PIXELS ((size_t)SIZE * SIZE * 4)
#define MAX_TILES 320
#define BUDGET 6000 /* points painted at once in a frame; more go to a worker */
#define KEEP 400    /* frames that a tile nobody sees is kept */

typedef struct Stroke { RidaStroke s; u64 hash; float reach; } Stroke; /* reach: half of the widest part */

typedef struct Job {
    u32 serial;
    u64 hash, base_hash;
    float scale;
    int x, y, n;
    Stroke *strokes;
    RidaPoint *points;
    u32 *base, *full;
    volatile LONG cancel;
} Job;

typedef struct Tile {
    u32 serial; /* 0 = free */
    u64 surface, hash;
    float scale;
    int tx, ty;
    GfxTexture *tex;
    u32 generation, used;
    /* everything but the last stroke, which is the one that grows while drawing */
    u32 *base;
    u64 base_hash;
    Job *job;
} Tile;

static Tile tiles[MAX_TILES];
static u32 frame_no = 1, serials;
static int left; /* of the budget */

static u64 surface;
static Stroke *strokes;
static int nstrokes, cstrokes;
static KArena copies;

/* ---- painting: any thread ---- */

typedef struct Mask { u8 *v; int x0, y0, x1, y1; } Mask;

/* Line from a to b with radius ra to rb; pixels keep the largest coverage. */
static void segment(Mask *m, float ax, float ay, float ra, float bx, float by, float rb) {
    float thin = K_MIN(ra + rb, 1); /* thinner than a pixel: one pixel, fainter */
    ra = K_MAX(ra, 0.5f), rb = K_MAX(rb, 0.5f);
    float big = K_MAX(ra, rb) + 1, dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy, inv = len2 > 1e-8f ? 1 / len2 : 0;
    int y0 = K_MAX((int)floorf(K_MIN(ay, by) - big), 0), y1 = K_MIN((int)ceilf(K_MAX(ay, by) + big), SIZE);
    int left_x = K_MAX((int)floorf(K_MIN(ax, bx) - big), 0), right_x = K_MIN((int)ceilf(K_MAX(ax, bx) + big), SIZE);
    if (y0 >= y1 || left_x >= right_x) return;
    m->x0 = K_MIN(m->x0, left_x), m->x1 = K_MAX(m->x1, right_x);
    m->y0 = K_MIN(m->y0, y0), m->y1 = K_MAX(m->y1, y1);
    for (int y = y0; y < y1; y++) {
        float py = (float)y + 0.5f - ay;
        int x0 = left_x, x1 = right_x;
        if (right_x - left_x > 24 && fabsf(dy) > 0.01f) { /* only the part of the line near this row */
            float t0 = K_CLAMP((py - big) / dy, 0, 1), t1 = K_CLAMP((py + big) / dy, 0, 1);
            float u = ax + dx * t0, v = ax + dx * t1;
            x0 = K_MAX(x0, (int)floorf(K_MIN(u, v) - big));
            x1 = K_MIN(x1, (int)ceilf(K_MAX(u, v) + big));
        }
        u8 *row = m->v + y * SIZE;
        for (int x = x0; x < x1; x++) {
            float px = (float)x + 0.5f - ax, t = K_CLAMP((px * dx + py * dy) * inv, 0.0f, 1.0f);
            float ex = px - t * dx, ey = py - t * dy, radius = ra + t * (rb - ra), d2 = ex * ex + ey * ey, out = radius + 0.5f;
            if (d2 >= out * out) continue;
            float c = radius > 0.5f && d2 <= (radius - 0.5f) * (radius - 0.5f) ? 1 : K_MIN(out - sqrtf(d2), 1);
            int v = (int)(c * thin * 255 + 0.5f);
            if (v > row[x]) row[x] = (u8)v;
        }
    }
}

static KPt tangent(RidaPoint a, RidaPoint b, RidaPoint c, float d1, float d2) {
    KPt t = {0, 0};
    float s = d1 + d2;
    if (d1 < 1e-4f || d2 < 1e-4f) return t;
    t.x = ((b.x - a.x) / d1 * d2 + (c.x - b.x) / d2 * d1) / s;
    t.y = ((b.y - a.y) / d1 * d2 + (c.y - b.y) / d2 * d1) / s;
    return t;
}

static float distance(RidaPoint a, RidaPoint b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

static void paint_stroke(u32 *px, u8 *cover, const Stroke *k, float scale, int ox, int oy) {
    const RidaStroke *s = &k->s;
    Mask m = {cover, SIZE, SIZE, 0, 0};
    int n = s->count, closed = (s->flags & RIDA_STROKE_CLOSED) && n > 2, smooth = (s->flags & RIDA_STROKE_SMOOTH) && n > 2;
    float z = s->scale * scale, half = s->width * z / 2, reach = k->reach * scale + 2;
    float x = s->x * scale - (float)ox, y = s->y * scale - (float)oy;
    const RidaPoint *p = s->points;
#define AT(i) p[closed ? ((i) + n) % n : K_CLAMP(i, 0, n - 1)]
    for (int i = 0; i < (n == 1 ? 1 : closed ? n : n - 1); i++) {
        RidaPoint a = AT(i), b = AT(i + 1);
        float ax = x + a.x * z, ay = y + a.y * z, bx = x + b.x * z, by = y + b.y * z;
        float len = distance(a, b), bend = smooth ? len * z / 2 : 0; /* how far a curve may go from its chord */
        if (K_MAX(ax, bx) + reach + bend < 0 || K_MIN(ax, bx) - reach - bend > SIZE || K_MAX(ay, by) + reach + bend < 0 ||
            K_MIN(ay, by) - reach - bend > SIZE)
            continue;
        int steps = smooth ? K_CLAMP((int)(len * z / 4) + 1, 1, 48) : 1;
        if (steps == 1) {
            segment(&m, ax, ay, a.w * half, bx, by, b.w * half);
            continue;
        }
        RidaPoint before = AT(i - 1), after = AT(i + 2);
        KPt t0 = tangent(before, a, b, distance(before, a), len), t1 = tangent(a, b, after, len, distance(b, after));
        if (t0.x == 0 && t0.y == 0) t0.x = (b.x - a.x) / len, t0.y = (b.y - a.y) / len;
        if (t1.x == 0 && t1.y == 0) t1.x = (b.x - a.x) / len, t1.y = (b.y - a.y) / len;
        float lx = ax, ly = ay, lw = a.w * half;
        for (int j = 1; j <= steps; j++) {
            float t = (float)j / (float)steps, u = 1 - t;
            float h0 = (1 + 2 * t) * u * u, h1 = t * u * u * len, h2 = t * t * (3 - 2 * t), h3 = -t * t * u * len;
            float qx = x + (a.x * h0 + t0.x * h1 + b.x * h2 + t1.x * h3) * z, qy = y + (a.y * h0 + t0.y * h1 + b.y * h2 + t1.y * h3) * z;
            float qw = (a.w * u + b.w * t) * half;
            segment(&m, lx, ly, lw, qx, qy, qw);
            lx = qx, ly = qy, lw = qw;
        }
    }
#undef AT
    u32 color = k_premul(s->argb);
    for (int j = m.y0; j < m.y1; j++) {
        u8 *c = cover + j * SIZE;
        for (int i = m.x0; i < m.x1; i++) {
            if (!c[i]) continue;
            u32 src = k_scale_px(color, c[i]), *d = px + j * SIZE + i;
            *d = src + k_scale_px(*d, 255 - (src >> 24));
        }
        memset(c + m.x0, 0, (size_t)(m.x1 - m.x0));
    }
}

/* ---- in a worker, when there is a lot ---- */

static void job_work(void *arg) {
    Job *j = arg;
    if (j->cancel) return;
    u8 *cover = k_alloc((size_t)SIZE * SIZE);
    j->base = k_alloc(PIXELS);
    j->full = k_alloc(PIXELS);
    for (int i = 0; i < j->n && !j->cancel; i++) {
        if (i == j->n - 1) memcpy(j->full, j->base, PIXELS);
        paint_stroke(i == j->n - 1 ? j->full : j->base, cover, &j->strokes[i], j->scale, j->x, j->y);
    }
    k_free(cover);
}

static void show(Tile *t, const u32 *px) {
    KRect all = {0, 0, SIZE, SIZE};
    if (t->tex && t->generation == gfx_generation()) {
        gfx_texture_update(t->tex, all, px, SIZE * 4);
    } else {
        t->tex = gfx_texture_new(SIZE, SIZE, 0, 0, px, SIZE * 4);
        t->generation = gfx_generation();
    }
}

static void job_done(void *arg) {
    Job *j = arg;
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (t->serial != j->serial || t->job != j) continue;
        t->job = NULL;
        if (!j->full || j->cancel) break;
        show(t, j->full);
        t->hash = j->hash;
        k_free(t->base);
        t->base = j->base;
        t->base_hash = j->base_hash;
        j->base = NULL;
    }
    k_free(j->base);
    k_free(j->full);
    k_free(j->strokes);
    k_free(j->points);
    k_free(j);
}

/* ---- tiles ---- */

static void drop(Tile *t) {
    if (t->job) InterlockedExchange(&t->job->cancel, 1);
    if (t->tex && t->generation == gfx_generation()) gfx_texture_free(t->tex);
    k_free(t->base);
    memset(t, 0, sizeof(*t));
}

static Tile *find(float scale, int tx, int ty) {
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (t->serial && t->surface == surface && t->tx == tx && t->ty == ty && t->scale == scale) return t;
    }
    return NULL;
}

static Tile *add(float scale, int tx, int ty) {
    Tile *t = NULL;
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *c = &tiles[i];
        if (!c->serial) {
            t = c;
            break;
        }
        if (c->used != frame_no && (!t || c->used < t->used)) t = c;
    }
    if (!t) return NULL;
    drop(t);
    t->serial = ++serials;
    t->surface = surface;
    t->scale = scale;
    t->tx = tx;
    t->ty = ty;
    return t;
}

void ink_frame_end(void) {
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (!t->serial || t->used == frame_no) continue;
        if (t->job || frame_no - t->used > KEEP) {
            drop(t);
            continue;
        }
        k_free(t->base);
        t->base = NULL;
        t->base_hash = 0;
    }
    frame_no++;
    left = BUDGET;
}

/* ---- describing ---- */

void ink_begin(u64 s) {
    surface = s;
    nstrokes = 0;
    k_arena_free(&copies);
}

void ink_stroke(const RidaStroke *s) {
    Stroke k;
    memset(&k, 0, sizeof(k));
    memcpy(&k.s, s, K_MIN(sizeof(k.s), (size_t)s->struct_size));
    if (!k.s.points || k.s.count < 1 || !(k.s.argb >> 24)) return;
    if (k.s.scale <= 0) k.s.scale = 1;
    size_t bytes = (size_t)k.s.count * sizeof(RidaPoint);
    if (!k.s.key) {
        RidaPoint *p = k_arena_alloc(&copies, bytes);
        memcpy(p, k.s.points, bytes);
        k.s.points = p;
        k.s.key = k_hash(p, bytes, 1);
        k.s.box[0] = k.s.box[1] = 1e30f;
        k.s.box[2] = k.s.box[3] = -1e30f;
        for (int i = 0; i < k.s.count; i++) {
            k.s.box[0] = K_MIN(k.s.box[0], p[i].x), k.s.box[1] = K_MIN(k.s.box[1], p[i].y);
            k.s.box[2] = K_MAX(k.s.box[2], p[i].x), k.s.box[3] = K_MAX(k.s.box[3], p[i].y);
        }
    }
    struct { u64 key; float v[4]; u32 color, flags; int n, pad; } id = {
        k.s.key, {k.s.width, k.s.x, k.s.y, k.s.scale}, k.s.argb, k.s.flags, k.s.count, 0};
    k.hash = k_hash(&id, sizeof(id), 2);
    k.reach = k.s.width * k.s.scale; /* a point may be up to twice as wide */
    K_PUSH(strokes, nstrokes, cstrokes, k);
}

typedef struct Cell { u64 hash; int n; } Cell;

static u64 chain(u64 h, u64 stroke) {
    h = (h ^ stroke) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 29;
}

/* Tiles that a stroke touches, both included. */
static KRect touched(const Stroke *k, float scale) {
    const RidaStroke *s = &k->s;
    /* a smooth curve may leave the box of its points a little */
    float slack = s->flags & RIDA_STROKE_SMOOTH ? K_MIN(K_MAX(s->box[2] - s->box[0], s->box[3] - s->box[1]) * 0.15f, 40) * s->scale : 0;
    float grow = (k->reach + slack) * scale + 2;
    KRect r = {(int)floorf(((s->x + s->box[0] * s->scale) * scale - grow) / SIZE), (int)floorf(((s->y + s->box[1] * s->scale) * scale - grow) / SIZE),
               (int)floorf(((s->x + s->box[2] * s->scale) * scale + grow) / SIZE), (int)floorf(((s->y + s->box[3] * s->scale) * scale + grow) / SIZE)};
    return r;
}

static void start_job(Tile *t, const int *list, int n, u64 hash, u64 base_hash, int points) {
    Job *j = k_alloc(sizeof(*j));
    j->serial = t->serial;
    j->hash = hash;
    j->base_hash = base_hash;
    j->scale = t->scale;
    j->x = t->tx * SIZE;
    j->y = t->ty * SIZE;
    j->n = n;
    j->strokes = k_alloc((size_t)n * sizeof(Stroke));
    RidaPoint *p = j->points = k_alloc((size_t)points * sizeof(RidaPoint));
    for (int i = 0; i < n; i++) {
        j->strokes[i] = strokes[list[i]];
        memcpy(p, j->strokes[i].s.points, (size_t)j->strokes[i].s.count * sizeof(RidaPoint));
        j->strokes[i].s.points = p;
        p += j->strokes[i].s.count;
    }
    t->job = j;
    job_run(JOB_NOW, job_work, job_done, j);
}

/* Brings a tile up to date, or asks for it. */
static void update(Tile *t, const Cell *cell) {
    static int *list, cap;
    static u32 *full;
    static u8 *cover;
    int n = 0, from = -1, points = 0;
    u64 h = 0, base_hash = 0;
    for (int i = 0; i < nstrokes; i++) {
        KRect k = touched(&strokes[i], t->scale);
        if (t->tx < k.x0 || t->tx > k.x1 || t->ty < k.y0 || t->ty > k.y1) continue;
        if (t->base && t->base_hash == h) from = n, points = 0;
        base_hash = h;
        h = chain(h, strokes[i].hash);
        points += strokes[i].s.count;
        K_PUSH(list, n, cap, i);
    }
    if (from < 0 && points > left && n > 1) {
        if (!t->job) start_job(t, list, n, cell->hash, base_hash, points);
        return;
    }
    if (from < 0) left -= points;
    if (!full) full = k_alloc(PIXELS), cover = k_alloc((size_t)SIZE * SIZE);
    if (!t->base) t->base = k_alloc(PIXELS);
    else if (from < 0) memset(t->base, 0, PIXELS);
    int x = t->tx * SIZE, y = t->ty * SIZE;
    for (int i = K_MAX(from, 0); i < n - 1; i++) paint_stroke(t->base, cover, &strokes[list[i]], t->scale, x, y);
    t->base_hash = base_hash;
    memcpy(full, t->base, PIXELS);
    paint_stroke(full, cover, &strokes[list[n - 1]], t->scale, x, y);
    show(t, full);
    t->hash = cell->hash;
    if (t->job) { /* what it was going to bring is old news */
        InterlockedExchange(&t->job->cancel, 1);
        t->job = NULL;
    }
}

/* After a zoom, what there was, stretched, until the good one is ready. */
static void stand_in(R cell, R page, float scale) {
    const Tile *best = NULL;
    for (int i = 0; i < MAX_TILES; i++) {
        const Tile *t = &tiles[i];
        if (t->serial && t->surface == surface && t->tex && t->scale != scale && t->generation == gfx_generation() && (!best || t->used > best->used)) best = t;
    }
    if (!best) return;
    float from = best->scale, k = scale / from * SIZE / ui.scale;
    ui_clip_push(cell);
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (!t->serial || t->surface != surface || !t->tex || t->scale != from || t->generation != gfx_generation()) continue;
        t->used = K_MAX(t->used, frame_no - 1); /* still useful */
        ui_image(r_make(page.x + (float)t->tx * k, page.y + (float)t->ty * k, k, k), t->tex, 0, 1);
    }
    ui_clip_pop();
}

void ink_end(R page, float zoom) {
    static Cell *cells;
    static int cap;
    R c = ui_clip();
    float scale = zoom * ui.scale, px = floorf(page.x * ui.scale + 0.5f), py = floorf(page.y * ui.scale + 0.5f);
    int tx0 = (int)floorf((c.x * ui.scale - px) / SIZE), tx1 = (int)floorf(((c.x + c.w) * ui.scale - px) / SIZE);
    int ty0 = (int)floorf((c.y * ui.scale - py) / SIZE), ty1 = (int)floorf(((c.y + c.h) * ui.scale - py) / SIZE);
    int w = tx1 - tx0 + 1, h = ty1 - ty0 + 1;
    if (!nstrokes || w < 1 || h < 1 || w > 64 || h > 64 || scale <= 0) return;
    if (w * h > cap) cap = w * h, cells = k_realloc(cells, (size_t)cap * sizeof(Cell));
    memset(cells, 0, (size_t)(w * h) * sizeof(Cell));
    for (int i = 0; i < nstrokes; i++) {
        KRect k = touched(&strokes[i], scale);
        for (int y = K_MAX(k.y0, ty0); y <= K_MIN(k.y1, ty1); y++)
            for (int x = K_MAX(k.x0, tx0); x <= K_MIN(k.x1, tx1); x++) {
                Cell *e = &cells[(y - ty0) * w + x - tx0];
                e->hash = chain(e->hash, strokes[i].hash);
                e->n++;
            }
    }
    page.x = px / ui.scale, page.y = py / ui.scale;
    float side = SIZE / ui.scale;
    for (int y = ty0; y <= ty1; y++)
        for (int x = tx0; x <= tx1; x++) {
            const Cell *e = &cells[(y - ty0) * w + x - tx0];
            Tile *t = find(scale, x, y);
            if (!e->n) {
                if (t) drop(t);
                continue;
            }
            if (!t && !(t = add(scale, x, y))) continue;
            t->used = frame_no;
            int lost = !t->tex || t->generation != gfx_generation();
            if (lost) t->tex = NULL;
            if (lost || t->hash != e->hash) update(t, e);
            R r = r_make(page.x + (float)x * side, page.y + (float)y * side, side, side);
            if (t->tex) ui_image(r, t->tex, 0, 1);
            else stand_in(r, page, scale);
        }
}