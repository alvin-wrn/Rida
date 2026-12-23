/* CPU back end: the same quads, drawn into a DIB. Used when there is no GPU. */
#include "render/gfx.h"

#include <dwmapi.h>
#include <math.h>

static HWND window;
static HDC mem;
static HBITMAP bitmap;
static HGDIOBJ old;
static u32 *pixels;
static int cw, ch;

static void drop(void) {
    if (bitmap) {
        SelectObject(mem, old);
        DeleteObject(bitmap);
    }
    bitmap = NULL;
    pixels = NULL;
}

static int init(HWND w) {
    window = w;
    mem = CreateCompatibleDC(NULL);
    return mem != NULL;
}

static void shutdown(void) {
    drop();
    if (mem) DeleteDC(mem);
    mem = NULL;
}

static int resize(int w, int h) {
    drop();
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    bitmap = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bitmap) return 0;
    old = SelectObject(mem, bitmap);
    pixels = bits;
    cw = w;
    ch = h;
    return 1;
}

static int texture_create(GfxTexture *t) {
    t->impl = k_try_alloc((size_t)t->w * (size_t)t->h * (t->alpha_only ? 1 : 4));
    return t->impl != NULL;
}

static void texture_destroy(GfxTexture *t) {
    k_free(t->impl);
    t->impl = NULL;
}

static void texture_update(GfxTexture *t, KRect r, const void *px, int stride) {
    size_t bpp = t->alpha_only ? 1 : 4;
    if (!t->impl) return;
    for (int y = r.y0; y < r.y1; y++)
        memcpy((u8 *)t->impl + ((size_t)y * (size_t)t->w + (size_t)r.x0) * bpp,
               (const u8 *)px + (ptrdiff_t)(y - r.y0) * stride, (size_t)(r.x1 - r.x0) * bpp);
}

/* Distance to a rounded box centred on the origin. */
static float box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r, qy = fabsf(py) - by + r;
    float ox = K_MAX(qx, 0), oy = K_MAX(qy, 0);
    return K_MIN(K_MAX(qx, qy), 0) + sqrtf(ox * ox + oy * oy) - r;
}

static u32 sample(const GfxTexture *t, float u, float v) {
    float fx = u * (float)t->w - 0.5f, fy = v * (float)t->h - 0.5f;
    int x = (int)floorf(fx), y = (int)floorf(fy);
    u32 tx = (u32)((fx - (float)x) * 256), ty = (u32)((fy - (float)y) * 256);
    int x0 = K_CLAMP(x, 0, t->w - 1), x1 = K_CLAMP(x + 1, 0, t->w - 1);
    int y0 = K_CLAMP(y, 0, t->h - 1), y1 = K_CLAMP(y + 1, 0, t->h - 1);
    const u32 *p = t->impl;
    u32 c[4] = {p[y0 * t->w + x0], p[y0 * t->w + x1], p[y1 * t->w + x0], p[y1 * t->w + x1]};
    u32 w[4] = {(256 - tx) * (256 - ty) >> 8, tx * (256 - ty) >> 8, (256 - tx) * ty >> 8, 0};
    w[3] = 256 - w[0] - w[1] - w[2];
    u32 rb = 0, ag = 0;
    for (int i = 0; i < 4; i++) {
        rb += (c[i] & 0xFF00FF) * w[i];
        ag += (c[i] >> 8 & 0xFF00FF) * w[i];
    }
    return (rb >> 8 & 0xFF00FF) | (ag & 0xFF00FF00);
}

static void quad(const GfxQuad *q, const GfxTexture *t, const KRect *d) {
    float grow = q->kind == QUAD_SHADOW ? q->blur : 0;
    /* same rule as the GPU: a pixel belongs to the quad if its centre does */
    int x0 = (int)ceilf(K_MAX(q->x - grow, q->clip[0]) - 0.5f), x1 = (int)ceilf(K_MIN(q->x + q->w + grow, q->clip[2]) - 0.5f);
    int y0 = (int)ceilf(K_MAX(q->y - grow, q->clip[1]) - 0.5f), y1 = (int)ceilf(K_MIN(q->y + q->h + grow, q->clip[3]) - 0.5f);
    x0 = K_MAX(x0, d->x0), x1 = K_MIN(x1, d->x1);
    y0 = K_MAX(y0, d->y0), y1 = K_MIN(y1, d->y1);
    if (x0 >= x1 || y0 >= y1) return;
    u32 solid = k_premul(q->color), alpha = q->color >> 24;
    float hw = q->w / 2, hh = q->h / 2, cx = q->x + hw, cy = q->y + hh;
    float du = (q->u1 - q->u0) / q->w, dv = (q->v1 - q->v0) / q->h;
    static u8 *cov;
    static u32 *line;
    static int cap;
    if (cap < x1 - x0) {
        cap = K_MAX(x1 - x0, 4096);
        cov = k_realloc(cov, (size_t)cap);
        line = k_realloc(line, (size_t)cap * 4);
    }
    int n = x1 - x0;
    for (int y = y0; y < y1; y++) {
        u32 *dst = pixels + (size_t)y * (size_t)cw + x0;
        float py = (float)y + 0.5f, v = q->v0 + (py - q->y) * dv;
        if (q->kind == QUAD_GLYPH) {
            int ty = K_CLAMP((int)(v * (float)t->h), 0, t->h - 1);
            int tx = (int)((q->u0 + ((float)x0 + 0.5f - q->x) * du) * (float)t->w);
            k_blend_row(dst, NULL, solid, (const u8 *)t->impl + (size_t)ty * (size_t)t->w + tx, NULL, n, 255, K_BLEND_NORMAL);
            continue;
        }
        const u8 *mask = NULL;
        if (q->kind == QUAD_SHADOW) {
            for (int x = 0; x < n; x++) {
                float k = K_CLAMP((box((float)(x0 + x) + 0.5f - cx, py - cy, hw, hh, q->radius) + q->blur) / (2 * q->blur), 0.0f, 1.0f);
                cov[x] = (u8)((1 - k * k * (3 - 2 * k)) * 255);
            }
            mask = cov;
        } else if (q->radius > 0 && fabsf(py - cy) > hh - q->radius - 1) {
            for (int x = 0; x < n; x++) {
                float k = 0.5f - box((float)(x0 + x) + 0.5f - cx, py - cy, hw, hh, q->radius);
                cov[x] = (u8)(K_CLAMP(k, 0.0f, 1.0f) * 255 + 0.5f);
            }
            mask = cov;
        }
        if (q->kind != QUAD_IMAGE) {
            k_blend_row(dst, NULL, solid, mask, NULL, n, 255, K_BLEND_NORMAL);
            continue;
        }
        int exact = fabsf(du * (float)t->w - 1) < 1e-4f && fabsf(dv * (float)t->h - 1) < 1e-4f && q->x == floorf(q->x) && q->y == floorf(q->y);
        if (exact) {
            int ty = K_CLAMP((int)(v * (float)t->h), 0, t->h - 1);
            int tx = (int)((q->u0 + ((float)x0 + 0.5f - q->x) * du) * (float)t->w);
            k_blend_row(dst, (const u32 *)t->impl + (size_t)ty * (size_t)t->w + tx, 0, mask, NULL, n, alpha, K_BLEND_NORMAL);
        } else {
            for (int x = 0; x < n; x++) line[x] = sample(t, q->u0 + ((float)(x0 + x) + 0.5f - q->x) * du, v);
            k_blend_row(dst, line, 0, mask, NULL, n, alpha, K_BLEND_NORMAL);
        }
    }
}

static int draw(const GfxFrame *f, const KRect *dirty, int n, int vsync) {
    if (!pixels) return 1;
    GdiFlush();
    HDC dc = GetDC(window);
    for (int d = 0; d < n; d++) {
        int ground = gfx_is_ground(f);
        u32 c = ground ? k_premul(f->quads[0].color) : 0;
        for (int y = dirty[d].y0; ground && y < dirty[d].y1; y++)
            for (int x = dirty[d].x0; x < dirty[d].x1; x++) pixels[(size_t)y * (size_t)cw + (size_t)x] = c;
        for (int i = ground; i < f->n; i++)
            if (!f->textures[i] || f->textures[i]->impl) quad(&f->quads[i], f->textures[i], &dirty[d]);
        BitBlt(dc, dirty[d].x0, dirty[d].y0, dirty[d].x1 - dirty[d].x0, dirty[d].y1 - dirty[d].y0, mem, dirty[d].x0, dirty[d].y0, SRCCOPY);
    }
    ReleaseDC(window, dc);
    if (vsync) DwmFlush();
    return 1;
}

const GfxBackend gfx_cpu = {"CPU", init, shutdown, resize, texture_create, texture_update, texture_destroy, draw};
