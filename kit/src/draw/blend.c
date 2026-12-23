#include "kit/draw.h"

#include <math.h>

static u32 mul255(u32 a, u32 b) {
    u32 t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

static float lum(const float c[3]) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

static float sat(const float c[3]) {
    return K_MAX(K_MAX(c[0], c[1]), c[2]) - K_MIN(K_MIN(c[0], c[1]), c[2]);
}

static void set_lum(float c[3], float l) {
    float d = l - lum(c);
    for (int i = 0; i < 3; i++) c[i] += d;
    float n = K_MIN(K_MIN(c[0], c[1]), c[2]), x = K_MAX(K_MAX(c[0], c[1]), c[2]);
    for (int i = 0; i < 3; i++) {
        if (n < 0) c[i] = l + (c[i] - l) * l / (l - n);
        if (x > 1) c[i] = l + (c[i] - l) * (1 - l) / (x - l);
    }
}

static void set_sat(float c[3], float s) {
    float n = K_MIN(K_MIN(c[0], c[1]), c[2]), x = K_MAX(K_MAX(c[0], c[1]), c[2]);
    for (int i = 0; i < 3; i++) c[i] = x > n ? (c[i] - n) * s / (x - n) : 0;
}

static float separable(KBlend m, float b, float s) {
    switch (m) {
    case K_BLEND_MULTIPLY: return b * s;
    case K_BLEND_SCREEN: return b + s - b * s;
    case K_BLEND_OVERLAY: return b <= 0.5f ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case K_BLEND_DARKEN: return K_MIN(b, s);
    case K_BLEND_LIGHTEN: return K_MAX(b, s);
    case K_BLEND_COLOR_DODGE: return b <= 0 ? 0 : s >= 1 ? 1 : K_MIN(1.0f, b / (1 - s));
    case K_BLEND_COLOR_BURN: return b >= 1 ? 1 : s <= 0 ? 0 : 1 - K_MIN(1.0f, (1 - b) / s);
    case K_BLEND_HARD_LIGHT: return s <= 0.5f ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case K_BLEND_SOFT_LIGHT: {
        if (s <= 0.5f) return b - (1 - 2 * s) * b * (1 - b);
        float d = b <= 0.25f ? ((16 * b - 12) * b + 4) * b : sqrtf(b);
        return b + (2 * s - 1) * (d - b);
    }
    case K_BLEND_DIFFERENCE: return fabsf(b - s);
    case K_BLEND_EXCLUSION: return b + s - 2 * b * s;
    default: return s;
    }
}

static u32 blend_px(u32 dst, u32 src, KBlend mode) {
    float as = (float)(src >> 24) / 255, ab = (float)(dst >> 24) / 255;
    if (as <= 0) return dst;
    float s[3], b[3], r[3];
    for (int i = 0; i < 3; i++) {
        s[i] = K_MIN(1.0f, (float)(src >> (16 - 8 * i) & 255) / 255 / as);
        b[i] = ab > 0 ? K_MIN(1.0f, (float)(dst >> (16 - 8 * i) & 255) / 255 / ab) : 0;
    }
    if (mode < K_BLEND_HUE) {
        for (int i = 0; i < 3; i++) r[i] = separable(mode, b[i], s[i]);
    } else if (mode == K_BLEND_HUE) {
        memcpy(r, s, sizeof(r));
        set_sat(r, sat(b));
        set_lum(r, lum(b));
    } else if (mode == K_BLEND_SATURATION) {
        memcpy(r, b, sizeof(r));
        set_sat(r, sat(s));
        set_lum(r, lum(b));
    } else if (mode == K_BLEND_COLOR) {
        memcpy(r, s, sizeof(r));
        set_lum(r, lum(b));
    } else {
        memcpy(r, b, sizeof(r));
        set_lum(r, lum(s));
    }
    float ar = as + ab - as * ab;
    u32 out = (u32)(ar * 255 + 0.5f) << 24;
    for (int i = 0; i < 3; i++) {
        float c = (1 - as) * ab * b[i] + (1 - ab) * as * s[i] + as * ab * r[i];
        out |= (u32)(K_CLAMP(c, 0.0f, 1.0f) * 255 + 0.5f) << (16 - 8 * i);
    }
    return out;
}

void k_blend_row(u32 *dst, const u32 *src, u32 solid, const u8 *cov, const u8 *mask, int n, u32 alpha, KBlend mode) {
    for (int i = 0; i < n; i++) {
        u32 a = cov ? cov[i] : 255;
        if (mask) a = mul255(a, mask[i]);
        if (alpha != 255) a = mul255(a, alpha);
        if (!a) continue;
        u32 s = src ? src[i] : solid;
        if (a != 255) s = k_scale_px(s, a);
        u32 sa = s >> 24;
        if (mode != K_BLEND_NORMAL) dst[i] = blend_px(dst[i], s, mode);
        else if (sa == 255) dst[i] = s;
        else if (sa) dst[i] = s + k_scale_px(dst[i], 255 - sa);
    }
}
