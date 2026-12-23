/* Inverse wavelet transforms: 5/3 reversible and 9/7 irreversible. */
#include "jpx.h"

#define LANES 16 /* lines lifted together, so that memory is walked along rows */

/* Takes from every other sample a multiple of its two neighbours, mirrored at
 * the ends. `n` is at least 2. */
static void step_97(float *t, int n, int first, float k) {
    for (int i = first; i < n; i += 2) {
        const float *l = t + (i > 0 ? i - 1 : i + 1) * LANES, *r = t + (i + 1 < n ? i + 1 : i - 1) * LANES;
        float *p = t + i * LANES;
        for (int c = 0; c < LANES; c++) p[c] -= k * (l[c] + r[c]);
    }
}

static void lift_97(float *t, int n, int odd) {
    const float k = 1.230174104914001f, ik = 1 / 1.230174104914001f;
    if (n == 1) {
        for (int c = 0; odd && c < LANES; c++) t[c] *= 0.5f;
        return;
    }
    for (int i = 0; i < n; i++)
        for (int c = 0; c < LANES; c++) t[i * LANES + c] *= (i + odd) & 1 ? ik : k;
    step_97(t, n, odd, 0.443506852043971f);
    step_97(t, n, !odd, 0.882911075530934f);
    step_97(t, n, odd, -0.052980118572961f);
    step_97(t, n, !odd, -1.586134342059924f);
}

/* Unsigned arithmetic: damaged coefficients may overflow, harmlessly. */
static void lift_53(i32 *t, int n, int odd) {
    if (n == 1) {
        for (int c = 0; odd && c < LANES; c++) t[c] >>= 1;
        return;
    }
    for (int pass = 0; pass < 2; pass++)
        for (int i = pass ? !odd : odd; i < n; i += 2) {
            const i32 *l = t + (i > 0 ? i - 1 : i + 1) * LANES, *r = t + (i + 1 < n ? i + 1 : i - 1) * LANES;
            i32 *p = t + i * LANES;
            for (int c = 0; c < LANES; c++) {
                u32 sum = (u32)l[c] + (u32)r[c];
                p[c] = pass ? (i32)((u32)p[c] + (u32)((i32)sum >> 1)) : (i32)((u32)p[c] - (u32)((i32)(sum + 2) >> 2));
            }
        }
}

/* Both transforms walk the data in the same way: rows in groups, turned so that
 * the lanes run across them, then columns in groups. Low samples come first in
 * storage and go to the even positions of the reference grid. */
#define SYNTHESIS(name, type, lift)                                                               \
    int name(type *a, size_t stride, int x0, int y0, int w, int h) {                              \
        if (w < 1 || h < 1) return 1;                                                             \
        type *t = k_try_alloc((size_t)K_MAX(w, h) * LANES * sizeof(type));                        \
        if (!t) return 0;                                                                         \
        int odd = x0 & 1, low = (w + !odd) / 2;                                                   \
        for (int y = 0; y < h; y += LANES) {                                                      \
            int m = K_MIN(LANES, h - y);                                                          \
            for (int c = 0; c < m; c++) {                                                         \
                type *row = a + (size_t)(y + c) * stride;                                         \
                for (int i = 0; i < low; i++) t[(2 * i + odd) * LANES + c] = row[i];              \
                for (int i = low; i < w; i++) t[(2 * (i - low) + !odd) * LANES + c] = row[i];     \
            }                                                                                     \
            lift(t, w, odd);                                                                      \
            for (int c = 0; c < m; c++) {                                                         \
                type *row = a + (size_t)(y + c) * stride;                                         \
                for (int i = 0; i < w; i++) row[i] = t[i * LANES + c];                            \
            }                                                                                     \
        }                                                                                         \
        odd = y0 & 1, low = (h + !odd) / 2;                                                       \
        for (int x = 0; x < w; x += LANES) {                                                      \
            size_t bytes = (size_t)K_MIN(LANES, w - x) * sizeof(type);                            \
            for (int i = 0; i < h; i++) {                                                         \
                int to = i < low ? 2 * i + odd : 2 * (i - low) + !odd;                            \
                memcpy(t + to * LANES, a + (size_t)i * stride + x, bytes);                        \
            }                                                                                     \
            lift(t, h, odd);                                                                      \
            for (int i = 0; i < h; i++) memcpy(a + (size_t)i * stride + x, t + i * LANES, bytes); \
        }                                                                                         \
        k_free(t);                                                                                \
        return 1;                                                                                 \
    }

SYNTHESIS(jpx_wavelet_53, i32, lift_53)
SYNTHESIS(jpx_wavelet_97, float, lift_97)
