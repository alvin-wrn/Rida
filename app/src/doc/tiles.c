#include "doc/tiles.h"

#include "core/jobs.h"

#include <math.h>

#define MAX_TILES 160 /* 1 MB each */

typedef struct Request {
    volatile long cancel;
    Document *d;
    LONG epoch;
    u32 serial, paper;
    int page, x, y, w, h, ok;
    float scale;
    u32 *px;
    Recolor recolor;
} Request;

typedef struct Tile {
    u32 serial; /* 0 = free slot */
    int page, tx, ty, w, h;
    float scale;
    GfxTexture *tex;
    Request *req;
    u32 used; /* frame */
    u32 generation;
    int failed;
} Tile;

static Tile tiles[MAX_TILES];
static u32 frame_no, next_serial;
static int pending;
static Recolor recolor;

static void render(void *arg) {
    Request *q = arg;
    if (q->cancel) return;
    q->px = k_try_alloc((size_t)q->w * (size_t)q->h * 4);
    if (!q->px) return;
    for (int i = 0; i < q->w * q->h; i++) q->px[i] = q->paper;
    RidaTile t = {q->scale, q->x, q->y, q->w, q->h, q->px, q->w, &q->cancel};
    AcquireSRWLockShared(&q->d->lock);
    if (q->epoch == q->d->epoch) q->ok = q->d->f->render(q->d->d, q->page, &t) == RIDA_OK && !q->cancel;
    ReleaseSRWLockShared(&q->d->lock);
    if (q->recolor.on && !q->cancel) recolor_pixels(q->px, q->w * q->h, &q->recolor);
}

static void rendered(void *arg) {
    Request *q = arg;
    pending--;
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (t->req != q) continue;
        t->req = NULL;
        if (q->cancel || q->epoch != q->d->epoch) {
            t->serial = 0; /* asked again if it is still wanted */
        } else if (q->px) {
            /* a page that failed half way still shows what it has */
            t->tex = gfx_texture_new(q->w, q->h, 0, 1, q->px, q->w * 4);
            t->generation = gfx_generation();
            t->failed = !t->tex;
        } else {
            t->failed = 1;
        }
    }
    k_free(q->px);
    document_unref(q->d);
    k_free(q);
}

static void drop(Tile *t) {
    if (t->req) InterlockedExchange(&t->req->cancel, 1);
    if (t->tex && t->generation == gfx_generation()) gfx_texture_free(t->tex);
    memset(t, 0, sizeof(*t));
}

void tiles_clear(void) {
    for (int i = 0; i < MAX_TILES; i++) drop(&tiles[i]);
}

int tiles_pending(void) { return pending; }
void tiles_frame_begin(const Recolor *c) {
    frame_no++;
    recolor = *c;
}

void tiles_frame_end(void) {
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (t->serial && t->req && t->used != frame_no) drop(t);
        if (t->serial && t->tex && t->generation != gfx_generation()) memset(t, 0, sizeof(*t));
    }
}

static Tile *find(int page, float scale, int tx, int ty) {
    for (int i = 0; i < MAX_TILES; i++) {
        Tile *t = &tiles[i];
        if (t->serial && t->page == page && t->tx == tx && t->ty == ty && t->scale == scale) return t;
    }
    return NULL;
}

static Tile *want(Document *d, int page, float scale, int tx, int ty, int pw, int ph, u32 paper, JobLevel level) {
    Tile *t = find(page, scale, tx, ty);
    if (t) {
        t->used = frame_no;
        return t;
    }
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
    t->serial = ++next_serial;
    t->page = page;
    t->tx = tx;
    t->ty = ty;
    t->scale = scale;
    t->w = K_MIN(TILE, pw - tx * TILE);
    t->h = K_MIN(TILE, ph - ty * TILE);
    t->used = frame_no;
    Request *q = k_alloc(sizeof(*q));
    document_ref(d);
    q->d = d;
    q->epoch = d->epoch;
    q->serial = t->serial;
    q->paper = paper;
    q->page = page;
    q->x = tx * TILE;
    q->y = ty * TILE;
    q->w = t->w;
    q->h = t->h;
    q->scale = scale;
    q->recolor = recolor;
    t->req = q;
    pending++;
    job_run(level, render, rendered, q);
    return t;
}

void tiles_draw(Document *d, int page, R r, float scale, u32 paper) {
    R c = ui_clip();
    /* the page snaps to physical pixels, and every tile inside with it */
    float px = floorf(r.x * ui.scale + 0.5f), py = floorf(r.y * ui.scale + 0.5f);
    int pw = K_MAX((int)(r.w * ui.scale + 0.5f), 1), ph = K_MAX((int)(r.h * ui.scale + 0.5f), 1);
    float x0 = K_MAX(c.x * ui.scale - px, 0), x1 = K_MIN((c.x + c.w) * ui.scale - px, (float)pw);
    float y0 = K_MAX(c.y * ui.scale - py, 0), y1 = K_MIN((c.y + c.h) * ui.scale - py, (float)ph);
    if (x1 <= x0 || y1 <= y0) return;
    int missing = 0, tx0 = (int)x0 / TILE, tx1 = ((int)ceilf(x1) - 1) / TILE, ty0 = (int)y0 / TILE, ty1 = ((int)ceilf(y1) - 1) / TILE;
    for (int ty = ty0; ty <= ty1; ty++)
        for (int tx = tx0; tx <= tx1; tx++) {
            Tile *t = want(d, page, scale, tx, ty, pw, ph, paper, JOB_NOW);
            if (!t || !t->tex) missing = 1;
        }
    if (missing) {
        for (int i = 0; i < MAX_TILES; i++) {
            Tile *t = &tiles[i];
            if (!t->serial || !t->tex || t->page != page || t->scale == scale || t->generation != gfx_generation()) continue;
            float k = scale / t->scale / ui.scale;
            ui_image(r_make(px / ui.scale + (float)(t->tx * TILE) * k, py / ui.scale + (float)(t->ty * TILE) * k, (float)t->w * k,
                            (float)t->h * k), t->tex, 0, 1);
        }
    }
    for (int ty = ty0; ty <= ty1; ty++)
        for (int tx = tx0; tx <= tx1; tx++) {
            Tile *t = find(page, scale, tx, ty);
            if (!t || !t->tex || t->generation != gfx_generation()) continue;
            ui_image(r_make((px + (float)(tx * TILE)) / ui.scale, (py + (float)(ty * TILE)) / ui.scale, (float)t->w / ui.scale,
                            (float)t->h / ui.scale), t->tex, 0, 1);
        }
}

void tiles_prefetch(Document *d, int page, float w, float h, float scale, u32 paper, float from, float to) {
    int pw = K_MAX((int)(w * ui.scale + 0.5f), 1), ph = K_MAX((int)(h * ui.scale + 0.5f), 1);
    int ty0 = (int)(K_MAX(from, 0) * ui.scale) / TILE, ty1 = ((int)(K_MIN(to, h) * ui.scale) - 1) / TILE;
    if (pending > jobs_workers() * 2 || pw > TILE * 6) return;
    for (int ty = ty0; ty <= ty1 && ty * TILE < ph; ty++)
        for (int tx = 0; tx * TILE < pw; tx++) want(d, page, scale, tx, ty, pw, ph, paper, JOB_SOON);
}
