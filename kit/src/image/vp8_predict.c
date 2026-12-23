/* Prediction from the pixels above and to the left, and the inverse transforms
 * that correct it (RFC 6386, sections 12 and 14). */
#include "vp8.h"

static u8 clip(int v) { return (u8)K_CLAMP(v, 0, 255); }

static void true_motion(u8 *p, int stride, int size) {
    const u8 *up = p - stride;
    for (int y = 0; y < size; y++, p += stride) {
        int d = p[-1] - up[-1];
        for (int x = 0; x < size; x++) p[x] = clip(up[x] + d);
    }
}

void k_vp8_predict(u8 *p, int stride, int size, int mode, int left, int above) {
    const u8 *up = p - stride;
    if (mode == K_VP8_TM) {
        true_motion(p, stride, size);
        return;
    }
    int v = 128;
    if (mode == K_VP8_DC && (left || above)) {
        int sum = 0, n = size * (left + above);
        for (int i = 0; i < size; i++) sum += (left ? p[i * stride - 1] : 0) + (above ? up[i] : 0);
        v = (sum + n / 2) / n;
    }
    for (int y = 0; y < size; y++, p += stride) {
        if (mode == K_VP8_V) memcpy(p, up, (size_t)size);
        else memset(p, mode == K_VP8_H ? p[-1] : v, (size_t)size);
    }
}

void k_vp8_predict4(u8 *p, int stride, int mode, const u8 *above_right) {
    enum { DC, TM, VE, HE, LD, RD, VR, VL, HD, HU };
    u8 e[13]; /* the edge, from the bottom left corner to the top right one */
    const u8 *up = p - stride;
    for (int i = 0; i < 4; i++) e[i] = p[(3 - i) * stride - 1];
    memcpy(e + 4, up - 1, 5);
    memcpy(e + 9, above_right, 4);
#define E2(i) (u8)((e[i] + e[(i) + 1] + 1) >> 1)
#define E3(i) (u8)((e[(i) - 1] + 2 * e[i] + e[(i) + 1] + 2) >> 2)
#define P(x, y) p[(x) + (y) * stride]
    switch (mode) {
    case DC: {
        int v = 4;
        for (int i = 0; i < 4; i++) v += e[i] + e[5 + i];
        for (int y = 0; y < 4; y++) memset(p + y * stride, v >> 3, 4);
        break;
    }
    case TM: true_motion(p, stride, 4); break;
    case VE:
        for (int x = 0; x < 4; x++) P(x, 0) = P(x, 1) = P(x, 2) = P(x, 3) = E3(5 + x);
        break;
    case HE:
        for (int y = 0; y < 3; y++) memset(p + y * stride, E3(3 - y), 4);
        memset(p + 3 * stride, (e[1] + 3 * e[0] + 2) >> 2, 4);
        break;
    case LD:
        for (int i = 0; i < 7; i++) {
            u8 v = i < 6 ? E3(6 + i) : (u8)((e[11] + 3 * e[12] + 2) >> 2);
            for (int y = K_MAX(i - 3, 0); y <= K_MIN(i, 3); y++) P(i - y, y) = v;
        }
        break;
    case RD:
        for (int i = 0; i < 7; i++) {
            u8 v = E3(1 + i);
            for (int y = 0; y < 4; y++)
                if (i + y >= 3 && i + y < 7) P(i + y - 3, y) = v;
        }
        break;
    case VR:
        P(0, 3) = E3(2);
        P(0, 2) = E3(3);
        P(1, 3) = P(0, 1) = E3(4);
        P(1, 2) = P(0, 0) = E2(4);
        P(2, 3) = P(1, 1) = E3(5);
        P(2, 2) = P(1, 0) = E2(5);
        P(3, 3) = P(2, 1) = E3(6);
        P(3, 2) = P(2, 0) = E2(6);
        P(3, 1) = E3(7);
        P(3, 0) = E2(7);
        break;
    case VL:
        P(0, 0) = E2(5);
        P(0, 1) = E3(6);
        P(0, 2) = P(1, 0) = E2(6);
        P(1, 1) = P(0, 3) = E3(7);
        P(1, 2) = P(2, 0) = E2(7);
        P(1, 3) = P(2, 1) = E3(8);
        P(2, 2) = P(3, 0) = E2(8);
        P(2, 3) = P(3, 1) = E3(9);
        P(3, 2) = E3(10);
        P(3, 3) = E3(11);
        break;
    case HD:
        P(0, 3) = E2(0);
        P(1, 3) = E3(1);
        P(0, 2) = P(2, 3) = E2(1);
        P(1, 2) = P(3, 3) = E3(2);
        P(2, 2) = P(0, 1) = E2(2);
        P(3, 2) = P(1, 1) = E3(3);
        P(2, 1) = P(0, 0) = E2(3);
        P(3, 1) = P(1, 0) = E3(4);
        P(2, 0) = E3(5);
        P(3, 0) = E3(6);
        break;
    case HU:
        P(0, 0) = E2(2);
        P(1, 0) = E3(2);
        P(2, 0) = P(0, 1) = E2(1);
        P(3, 0) = P(1, 1) = E3(1);
        P(2, 1) = P(0, 2) = E2(0);
        P(3, 1) = P(1, 2) = (u8)((e[1] + 3 * e[0] + 2) >> 2);
        P(2, 2) = P(3, 2) = e[0];
        memset(p + 3 * stride, e[0], 4);
        break;
    }
}

/* Multiplications by sqrt(2) times the cosine and the sine of pi / 8. In 64
 * bits for what damaged files bring. */
static int c1(int v) { return (int)((i64)v * 20091 >> 16) + v; }
static int s1(int v) { return (int)((i64)v * 35468 >> 16); }

void k_vp8_idct(const int16_t *in, u8 *p, int stride) {
    int t[16];
    for (int i = 0; i < 4; i++) {
        int a = in[i] + in[8 + i], b = in[i] - in[8 + i];
        int c = s1(in[4 + i]) - c1(in[12 + i]), d = c1(in[4 + i]) + s1(in[12 + i]);
        t[i] = a + d;
        t[4 + i] = b + c;
        t[8 + i] = b - c;
        t[12 + i] = a - d;
    }
    for (int y = 0; y < 4; y++, p += stride) {
        const int *r = t + y * 4;
        int a = r[0] + r[2] + 4, b = r[0] - r[2] + 4, c = s1(r[1]) - c1(r[3]), d = c1(r[1]) + s1(r[3]);
        p[0] = clip(p[0] + ((a + d) >> 3));
        p[1] = clip(p[1] + ((b + c) >> 3));
        p[2] = clip(p[2] + ((b - c) >> 3));
        p[3] = clip(p[3] + ((a - d) >> 3));
    }
}

void k_vp8_iwht(const int16_t *in, int16_t *out) {
    int t[16];
    for (int i = 0; i < 4; i++) {
        int a = in[i] + in[12 + i], b = in[4 + i] + in[8 + i], c = in[4 + i] - in[8 + i], d = in[i] - in[12 + i];
        t[i] = a + b;
        t[4 + i] = d + c;
        t[8 + i] = a - b;
        t[12 + i] = d - c;
    }
    for (int y = 0; y < 4; y++, out += 64) {
        const int *r = t + y * 4;
        int a = r[0] + r[3] + 3, b = r[1] + r[2], c = r[1] - r[2], d = r[0] - r[3] + 3;
        out[0] = (int16_t)((a + b) >> 3);
        out[16] = (int16_t)((d + c) >> 3);
        out[32] = (int16_t)((a - b) >> 3);
        out[48] = (int16_t)((d - c) >> 3);
    }
}
