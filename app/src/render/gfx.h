/*
 * Rendering of the interface. A frame is a list of quads in physical pixels;
 * two interchangeable back ends draw it (Direct3D 11 and plain CPU).
 *
 * The list is rebuilt for every frame, but only what differs from the previous
 * frame reaches a back end: see damage.c.
 */
#ifndef APP_GFX_H
#define APP_GFX_H

#include "kit/draw.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef enum { QUAD_RECT, QUAD_GLYPH, QUAD_IMAGE, QUAD_SHADOW } QuadKind;

typedef struct GfxTexture GfxTexture;
struct GfxTexture {
    int w, h;
    int alpha_only; /* 8-bit coverage instead of premultiplied BGRA */
    int opaque;
    const struct GfxBackend *owner; /* who made impl, and so who destroys it */
    int place;                      /* in the list of gfx.c */
    u32 id, version; /* version changes with every update, for damage.c */
    void *impl;
};

/* Layout shared with ui_shader.hlsl. */
typedef struct GfxQuad {
    float x, y, w, h;
    float u0, v0, u1, v1; /* 0..1 */
    float clip[4];        /* x0, y0, x1, y1 */
    u32 color;            /* 0xAARRGGBB, not premultiplied; tints glyphs, fades images */
    float kind, radius, blur;
} GfxQuad;

typedef struct GfxFrame {
    GfxQuad *quads;
    GfxTexture **textures; /* one per quad, NULL if none */
    int n, cap;
    u32 clear;
} GfxFrame;

typedef struct GfxBackend {
    const char *name;
    int (*init)(HWND window);
    void (*shutdown)(void);
    int (*resize)(int w, int h);
    int (*texture_create)(GfxTexture *t);
    void (*texture_update)(GfxTexture *t, KRect r, const void *px, int stride_bytes);
    void (*texture_destroy)(GfxTexture *t);
    /* Redraws only `dirty`. Returns 0 if the device was lost. */
    int (*draw)(const GfxFrame *f, const KRect *dirty, int ndirty, int vsync);
} GfxBackend;

extern const GfxBackend gfx_d3d11, gfx_cpu;

typedef enum { GFX_AUTO, GFX_GPU, GFX_CPU } GfxMode;

/* A graphics card, as Windows ranks them. */
typedef struct GfxAdapter {
    char name[128], key[24]; /* key: what the setting keeps, "10de:25a2" */
    LUID luid;
    u64 memory;              /* its own, in bytes */
    int saver, fast;         /* the one that uses least power; the most powerful */
} GfxAdapter;
int gfx_adapters(const GfxAdapter **v);

/* `gpu` is the key of a card, for GFX_GPU; NULL or unknown = as automatic. */
int gfx_init(HWND window, GfxMode mode, const char *gpu);
/* The same while running: it takes effect after the frame being drawn. */
void gfx_choose(GfxMode mode, const char *gpu);
void gfx_power_changed(void); /* or the screens did: automatic decides again */
/* What automatic chooses now: plugged in, the card the screen hangs from, which
 * need not copy every frame to another one; on battery, the one that uses least. */
const GfxAdapter *gfx_automatic(void);
int gfx_on_battery(void);     /* or saving energy */
void gfx_shutdown(void);
void gfx_resize(int w, int h);
const char *gfx_name(void);       /* "Direct3D 11" or "CPU" */
const char *gfx_adapter(void);    /* graphics card, "" on the CPU */
void gfx_set_adapter(const char *name);
int gfx_d3d11_list(GfxAdapter *v, int max); /* gfx_d3d11.c */
int gfx_d3d11_of_screen(HMONITOR m, LUID *luid);
/* Waking up a card may take more than a second. A worker makes the device, NULL
 * if it cannot; the next init takes it (or, with NULL, makes its own). */
void *gfx_d3d11_prepare(const LUID *luid);
void gfx_d3d11_adopt(void *prepared);
void gfx_d3d11_use(const LUID *luid);       /* card for the next init; NULL = any */
/* Goes up when the device is recreated: textures from before are gone. */
u32 gfx_generation(void);

/* UI thread only. */
GfxTexture *gfx_texture_new(int w, int h, int alpha_only, int opaque, const void *px, int stride_bytes);
void gfx_texture_update(GfxTexture *t, KRect r, const void *px, int stride_bytes);
void gfx_texture_free(GfxTexture *t);

void gfx_push(GfxFrame *f, const GfxQuad *q, GfxTexture *t);
void gfx_present(GfxFrame *f, int vsync); /* no-op when nothing changed */
/* True if quad 0 covers the whole window: it is then drawn without blending. */
int gfx_is_ground(const GfxFrame *f);
void gfx_invalidate(void);                /* next present redraws everything */

typedef struct GfxStats {
    int quads, drawn_quads, dirty_rects;
    float dirty_share; /* 0..1 of the window */
    u32 frames, skipped;
} GfxStats;
const GfxStats *gfx_stats(void);

/* damage.c */
int damage_compute(GfxFrame *f, int w, int h, int everything, KRect *out, int max);
int damage_cull(GfxFrame *f); /* drops hidden quads, returns how many are left */

#endif
