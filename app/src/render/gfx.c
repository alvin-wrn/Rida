/* Chooses a back end and keeps the interface working if the GPU goes away. */
#include "render/gfx.h"

#include "core/log.h"

static const GfxBackend *backend;
static HWND window;
static int width, height, everything = 1;
static u32 generation = 1, next_id;
static char adapter[128];
static GfxStats stats;

static int start(const GfxBackend *b) {
    if (!b->init(window)) return 0;
    backend = b;
    everything = 1;
    app_log("render: %s %s", b->name, adapter);
    return 1;
}

int gfx_init(HWND w, GfxMode mode) {
    window = w;
    if (mode != GFX_CPU && start(&gfx_d3d11)) return 1;
    adapter[0] = 0;
    return start(&gfx_cpu);
}

void gfx_shutdown(void) {
    if (backend) backend->shutdown();
    backend = NULL;
}

const char *gfx_name(void) { return backend ? backend->name : ""; }
const char *gfx_adapter(void) { return adapter; }
void gfx_set_adapter(const char *name) { k_strlcpy(adapter, name, sizeof(adapter)); }
u32 gfx_generation(void) { return generation; }
const GfxStats *gfx_stats(void) { return &stats; }
void gfx_invalidate(void) { everything = 1; }

/* The device was removed (driver update, GPU unplugged...): try it once more
 * and otherwise carry on without a GPU. */
static void recover(void) {
    app_log("render: device lost");
    backend->shutdown();
    generation++;
    if (backend != &gfx_d3d11 || !start(&gfx_d3d11)) start(&gfx_cpu);
    if (width) backend->resize(width, height);
}

void gfx_resize(int w, int h) {
    if (w == width && h == height) return;
    width = w;
    height = h;
    everything = 1;
    if (w > 0 && h > 0 && !backend->resize(w, h)) recover();
}

GfxTexture *gfx_texture_new(int w, int h, int alpha_only, int opaque, const void *px, int stride) {
    GfxTexture *t = k_alloc(sizeof(*t));
    t->w = w;
    t->h = h;
    t->alpha_only = alpha_only;
    t->opaque = opaque;
    t->id = ++next_id;
    if (!backend->texture_create(t)) {
        k_free(t);
        return NULL;
    }
    if (px) {
        KRect r = {0, 0, w, h};
        gfx_texture_update(t, r, px, stride);
    }
    return t;
}

void gfx_texture_update(GfxTexture *t, KRect r, const void *px, int stride) {
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    t->version++;
    backend->texture_update(t, r, px, stride);
}

/* The frame being built may already point to a texture that is let go later in
 * the same frame, so the real release waits until it has been drawn. */
static GfxTexture **doomed;
static int ndoomed, cdoomed;

void gfx_texture_free(GfxTexture *t) {
    if (t) K_PUSH(doomed, ndoomed, cdoomed, t);
}

static void bury(void) {
    for (int i = 0; i < ndoomed; i++) {
        backend->texture_destroy(doomed[i]);
        k_free(doomed[i]);
    }
    ndoomed = 0;
}

void gfx_push(GfxFrame *f, const GfxQuad *q, GfxTexture *t) {
    if (f->n == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 1024;
        f->quads = k_realloc(f->quads, (size_t)f->cap * sizeof(*f->quads));
        f->textures = k_realloc(f->textures, (size_t)f->cap * sizeof(*f->textures));
    }
    f->quads[f->n] = *q;
    f->textures[f->n++] = t;
}

int gfx_is_ground(const GfxFrame *f) {
    const GfxQuad *q = f->quads;
    return f->n && q->kind == QUAD_RECT && q->radius <= 0 && q->x <= 0 && q->y <= 0 && q->clip[0] <= 0 && q->clip[1] <= 0 &&
           K_MIN(q->x + q->w, q->clip[2]) >= (float)width && K_MIN(q->y + q->h, q->clip[3]) >= (float)height;
}

static void present(GfxFrame *f, int vsync) {
    KRect dirty[12];
    if (width <= 0 || height <= 0 || !backend) return;
    stats.quads = f->n;
    stats.drawn_quads = damage_cull(f);
    int n = damage_compute(f, width, height, everything, dirty, K_COUNT(dirty));
    double area = 0;
    for (int i = 0; i < n; i++) area += (double)(dirty[i].x1 - dirty[i].x0) * (dirty[i].y1 - dirty[i].y0);
    stats.dirty_rects = n;
    stats.dirty_share = (float)(area / ((double)width * height));
    if (!n) {
        stats.skipped++;
        if (vsync) Sleep(8); /* an animation that changed no pixel must not spin */
        return;
    }
    stats.frames++;
    everything = 0;
    if (!backend->draw(f, dirty, n, vsync)) recover();
}

void gfx_present(GfxFrame *f, int vsync) {
    present(f, vsync);
    if (backend) bury();
}
