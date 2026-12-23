/* Chooses a back end and keeps the interface working if the GPU goes away. */
#include "render/gfx.h"

#include "core/jobs.h"
#include "core/log.h"

static const GfxBackend *backend;
static HWND window;
static int width, height, everything = 1;
static u32 generation = 1, next_id;
static char adapter[128];
static GfxStats stats;

/* Every texture there is: when the card changes, all of them go at once. */
static GfxTexture **live;
static int nlive, clive;

static GfxMode mode;
static char gpu[24];
static int choose_again;

static int start(const GfxBackend *b) {
    LARGE_INTEGER t0, t1, f;
    QueryPerformanceCounter(&t0);
    if (!b->init(window)) return 0;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    backend = b;
    everything = 1;
    app_log("render: %s %s, ready in %.0f ms", b->name, adapter, (double)(t1.QuadPart - t0.QuadPart) * 1000 / (double)f.QuadPart);
    return 1;
}

int gfx_adapters(const GfxAdapter **v) {
    static GfxAdapter list[8];
    static int n = -1;
    if (n < 0) n = gfx_d3d11_list(list, K_COUNT(list));
    *v = list;
    return n;
}

int gfx_on_battery(void) {
    SYSTEM_POWER_STATUS s;
    return GetSystemPowerStatus(&s) && (s.ACLineStatus == 0 || s.SystemStatusFlag == 1);
}

const GfxAdapter *gfx_automatic(void) {
    const GfxAdapter *v;
    LUID id;
    int n = gfx_adapters(&v);
    if (n > 1 && !gfx_on_battery() && gfx_d3d11_of_screen(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &id))
        for (int i = 0; i < n; i++)
            if (v[i].luid.LowPart == id.LowPart && v[i].luid.HighPart == id.HighPart) return &v[i];
    for (int i = 0; i < n; i++)
        if (v[i].saver) return &v[i];
    return n ? v : NULL;
}

static const GfxAdapter *pick(void) {
    const GfxAdapter *v;
    int n = gfx_adapters(&v);
    for (int i = 0; i < n && mode == GFX_GPU; i++)
        if (!strcmp(v[i].key, gpu)) return &v[i];
    return gfx_automatic();
}

static int start_best(void) {
    adapter[0] = 0;
    if (mode != GFX_CPU) {
        const GfxAdapter *a = pick();
        gfx_d3d11_use(a ? &a->luid : NULL);
        if (start(&gfx_d3d11)) return 1;
        gfx_d3d11_use(NULL);
        if (a && start(&gfx_d3d11)) return 1;
        adapter[0] = 0;
    }
    return start(&gfx_cpu);
}

int gfx_init(HWND w, GfxMode m, const char *key) {
    window = w;
    mode = m;
    k_strlcpy(gpu, key ? key : "", sizeof(gpu));
    return start_best();
}

static void stop(void) {
    for (int i = 0; i < nlive; i++) live[i]->owner->texture_destroy(live[i]);
    nlive = 0;
    if (backend) backend->shutdown();
    backend = NULL;
}

void gfx_shutdown(void) { stop(); }

void gfx_choose(GfxMode m, const char *key) {
    mode = m;
    k_strlcpy(gpu, key ? key : "", sizeof(gpu));
    choose_again = 1;
}

void gfx_power_changed(void) {
    if (mode == GFX_AUTO) choose_again = 1;
}

static void replace(void) {
    stop();
    generation++;
    start_best();
    gfx_d3d11_adopt(NULL); /* in case it was not used */
    if (width) backend->resize(width, height);
    InvalidateRect(window, NULL, FALSE);
}

typedef struct Waking { LUID luid; void *made; } Waking;
static int waking;

static void wake_work(void *arg) {
    Waking *w = arg;
    w->made = gfx_d3d11_prepare(&w->luid);
}

/* If something else was chosen meanwhile, it is thrown away. */
static void wake_done(void *arg) {
    Waking *w = arg;
    const GfxAdapter *a = mode == GFX_CPU ? NULL : pick();
    waking = 0;
    gfx_d3d11_adopt(w->made);
    if (backend && a && a->luid.LowPart == w->luid.LowPart && a->luid.HighPart == w->luid.HighPart) {
        replace();
    } else {
        gfx_d3d11_adopt(NULL);
        choose_again = 1;
        InvalidateRect(window, NULL, FALSE);
    }
    k_free(w);
}

static void change(void) {
    if (waking) return; /* it looks again when it ends */
    const GfxAdapter *a = mode == GFX_CPU ? NULL : pick();
    choose_again = 0;
    if (a ? backend == &gfx_d3d11 && !strcmp(a->name, adapter) : backend == &gfx_cpu) return;
    if (!a) {
        replace();
        return;
    }
    Waking *w = k_alloc(sizeof(*w));
    w->luid = a->luid;
    waking = 1;
    job_run(JOB_NOW, wake_work, wake_done, w);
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
    stop();
    generation++;
    start_best();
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
    t->owner = backend;
    if (!backend->texture_create(t)) {
        k_free(t);
        return NULL;
    }
    t->place = nlive;
    K_PUSH(live, nlive, clive, t);
    if (px) {
        KRect r = {0, 0, w, h};
        gfx_texture_update(t, r, px, stride);
    }
    return t;
}

void gfx_texture_update(GfxTexture *t, KRect r, const void *px, int stride) {
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    t->version++;
    if (!t->impl) return;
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
        GfxTexture *t = doomed[i];
        if (t->impl) {
            t->owner->texture_destroy(t);
            live[t->place] = live[--nlive];
            live[t->place]->place = t->place;
        }
        k_free(t);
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
    if (choose_again && backend) change();
}
