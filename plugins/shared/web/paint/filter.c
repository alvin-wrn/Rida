/* What filters do to pixels, for CSS and SVG alike. */
#include "web/paint/paint.h"

#include <math.h>

/* ---- blur ---------------------------------------------------------------------- */

/* Mean of `d` pixels around each one, `lead` of them before it. */
static void box_line(const u32 *s, u32 *o, int n, int step, int d, int lead) {
    u32 sum[4] = {0, 0, 0, 0}, half = (u32)d / 2;
    for (int i = -lead; i < d - lead; i++)
        for (int c = 0; c < 4 && i >= 0 && i < n; c++) sum[c] += s[i * step] >> (c * 8) & 255;
    for (int i = 0; i < n; i++) {
        o[i * step] = (sum[0] + half) / (u32)d | (sum[1] + half) / (u32)d << 8 | (sum[2] + half) / (u32)d << 16 | (sum[3] + half) / (u32)d << 24;
        int out = i - lead, in = i - lead + d;
        if (out >= 0) for (int c = 0; c < 4; c++) sum[c] -= s[out * step] >> (c * 8) & 255;
        if (in < n) for (int c = 0; c < 4; c++) sum[c] += s[in * step] >> (c * 8) & 255;
    }
}

static void kernel_line(const u32 *s, u32 *o, int n, int step, const float *k, int r) {
    for (int i = 0; i < n; i++) {
        float v[4] = {0.5f, 0.5f, 0.5f, 0.5f};
        for (int j = K_MAX(-r, -i); j <= r && i + j < n; j++)
            for (int c = 0; c < 4; c++) v[c] += k[j < 0 ? -j : j] * (float)(s[(i + j) * step] >> (c * 8) & 255);
        o[i * step] = (u32)v[0] | (u32)v[1] << 8 | (u32)v[2] << 16 | (u32)v[3] << 24;
    }
}

static void blur_axis(u32 *px, u32 *tmp, int n, int step, int lines, int next, float sigma) {
    if (sigma < 0.05f) return;
    if (sigma < 2) {
        float k[8], sum = 0;
        int r = K_MIN((int)ceilf(sigma * 3), 7);
        for (int i = 0; i <= r; i++) sum += (k[i] = expf(-(float)(i * i) / (2 * sigma * sigma))) * (i ? 2.0f : 1.0f);
        for (int i = 0; i <= r; i++) k[i] /= sum;
        for (int l = 0; l < lines; l++) kernel_line(px + (ptrdiff_t)l * next, tmp + (ptrdiff_t)l * next, n, step, k, r);
        memcpy(px, tmp, (size_t)n * (size_t)lines * sizeof(*px));
        return;
    }
    /* three boxes one after another look like the bell */
    int d = K_CLAMP((int)(sigma * 1.8799712f + 0.5f), 1, 4000), odd = d & 1;
    for (int l = 0; l < lines; l++) {
        u32 *a = px + (ptrdiff_t)l * next, *b = tmp + (ptrdiff_t)l * next;
        box_line(a, b, n, step, d, d / 2);
        box_line(b, a, n, step, d, odd ? d / 2 : d / 2 - 1);
        box_line(a, b, n, step, odd ? d : d + 1, d / 2);
    }
    memcpy(px, tmp, (size_t)n * (size_t)lines * sizeof(*px));
}

void web_fx_blur(u32 *px, int w, int h, float sx, float sy) {
    if (w <= 0 || h <= 0) return;
    u32 *tmp = k_alloc((size_t)w * (size_t)h * sizeof(*tmp));
    blur_axis(px, tmp, w, 1, h, w, sx);
    blur_axis(px, tmp, h, w, w, 1, sy);
    k_free(tmp);
}

/* ---- colours ---------------------------------------------------------------------- */

static float to_linear(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }
static float to_srgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f; }

void web_fx_matrix(u32 *px, int n, const float m[20], int linear) {
    float curve[256];
    u32 last = 0, result = 0;
    int have = 0;
    for (int i = 0; i < 256; i++) curve[i] = linear ? to_linear((float)i / 255) : (float)i / 255;
    for (int i = 0; i < n; i++) {
        if (have && px[i] == last) { /* flat areas are the rule */
            px[i] = result;
            continue;
        }
        u32 c = last = px[i], a = c >> 24;
        float v[4], o[4];
        for (int k = 0; k < 3; k++) v[k] = a ? curve[K_MIN(((c >> (16 - 8 * k) & 255) * 255 + a / 2) / a, 255u)] : 0;
        v[3] = (float)a / 255;
        for (int k = 0; k < 4; k++) {
            const float *q = m + 5 * k;
            o[k] = K_CLAMP(q[0] * v[0] + q[1] * v[1] + q[2] * v[2] + q[3] * v[3] + q[4], 0, 1);
            if (linear && k < 3) o[k] = to_srgb(o[k]);
        }
        px[i] = result = k_premul((u32)(o[3] * 255 + 0.5f) << 24 | (u32)(o[0] * 255 + 0.5f) << 16 | (u32)(o[1] * 255 + 0.5f) << 8 | (u32)(o[2] * 255 + 0.5f));
        have = 1;
    }
}

void web_fx_color_matrix(int op, float v, float m[20]) {
    memset(m, 0, 20 * sizeof(*m));
    m[0] = m[6] = m[12] = m[18] = 1;
    float *r = m, *g = m + 5, *b = m + 10;
#define ROWS(a0, a1, a2, b0, b1, b2, c0, c1, c2) \
    (r[0] = (a0), r[1] = (a1), r[2] = (a2), g[0] = (b0), g[1] = (b1), g[2] = (b2), b[0] = (c0), b[1] = (c1), b[2] = (c2))
    switch (op) {
    case FILTER_BRIGHTNESS: r[0] = g[1] = b[2] = v; break;
    case FILTER_CONTRAST: r[0] = g[1] = b[2] = v, r[4] = g[4] = b[4] = 0.5f - 0.5f * v; break;
    case FILTER_INVERT: v = K_MIN(v, 1), r[0] = g[1] = b[2] = 1 - 2 * v, r[4] = g[4] = b[4] = v; break;
    case FILTER_OPACITY: m[18] = K_MIN(v, 1); break;
    case FILTER_GRAY: v = 1 - K_MIN(v, 1); /* fall through */
    case FILTER_SATURATE:
        ROWS(0.213f + 0.787f * v, 0.715f - 0.715f * v, 0.072f - 0.072f * v, 0.213f - 0.213f * v, 0.715f + 0.285f * v, 0.072f - 0.072f * v,
             0.213f - 0.213f * v, 0.715f - 0.715f * v, 0.072f + 0.928f * v);
        break;
    case FILTER_SEPIA:
        v = 1 - K_MIN(v, 1);
        ROWS(0.393f + 0.607f * v, 0.769f - 0.769f * v, 0.189f - 0.189f * v, 0.349f - 0.349f * v, 0.686f + 0.314f * v, 0.168f - 0.168f * v,
             0.272f - 0.272f * v, 0.534f - 0.534f * v, 0.131f + 0.869f * v);
        break;
    case FILTER_HUE: {
        float c = cosf(v * (float)K_PI / 180), s = sinf(v * (float)K_PI / 180);
        ROWS(0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f,
             0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.14f, 0.072f - c * 0.072f - s * 0.283f,
             0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f);
        break;
    }
    }
#undef ROWS
}

void web_fx_shadow(u32 *px, int w, int h, float dx, float dy, float sigma, u32 color) {
    if (w <= 0 || h <= 0) return;
    u32 *s = k_alloc((size_t)w * (size_t)h * sizeof(*s)), ink = k_premul(color);
    int ix = (int)floorf(dx + 0.5f), iy = (int)floorf(dy + 0.5f);
    for (int y = K_MAX(iy, 0); y < h && y - iy < h; y++)
        for (int x = K_MAX(ix, 0); x < w && x - ix < w; x++) s[y * w + x] = k_scale_px(ink, px[(y - iy) * w + x - ix] >> 24);
    web_fx_blur(s, w, h, sigma, sigma);
    for (int i = 0; i < w * h; i++) px[i] = px[i] + k_scale_px(s[i], 255 - (px[i] >> 24));
    k_free(s);
}
