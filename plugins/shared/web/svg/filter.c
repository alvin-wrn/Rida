/* <filter>: a chain of operations on what has been painted. */
#include "web/svg/draw.h"

#include <math.h>

#define MAX_STEPS 48

typedef struct Image { const char *name; u32 *px; int linear; } Image; /* px: premultiplied, as big as the layer */

typedef struct Fx {
    Svg s;
    Painter *p;
    KMat m;            /* user space to device */
    float scale;
    KRect at;          /* what the layer covers */
    int w, h, box_units, n;
    size_t count;
    RectF box, region;
    Image v[MAX_STEPS + 2];
} Fx;

static float to_linear(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }
static float to_srgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f; }

/* Applies a curve to the colour of every pixel; `a`: to its opacity. */
static void curves(u32 *px, size_t n, u8 (*c)[256], const u8 *a) {
    for (size_t i = 0; i < n; i++) {
        u32 v = px[i], o = v >> 24;
        if (!o && !(a && a[0])) continue;
        u32 r = o ? K_MIN(((v >> 16 & 255) * 255 + o / 2) / o, 255u) : 0, g = o ? K_MIN(((v >> 8 & 255) * 255 + o / 2) / o, 255u) : 0;
        u32 b = o ? K_MIN(((v & 255) * 255 + o / 2) / o, 255u) : 0;
        px[i] = k_premul((u32)(a ? a[o] : o) << 24 | (u32)c[0][r] << 16 | (u32)c[1][g] << 8 | c[2][b]);
    }
}

static void convert(Fx *f, u32 *px, int *is, int want) {
    if (*is == want) return;
    u8 c[3][256];
    for (int i = 0; i < 256; i++) {
        float v = (float)i / 255;
        c[0][i] = c[1][i] = c[2][i] = (u8)(K_CLAMP(want ? to_linear(v) : to_srgb(v), 0, 1) * 255 + 0.5f);
    }
    curves(px, f->count, c, NULL);
    *is = want;
}

static u32 *blank(const Fx *f) { return k_alloc(f->count * sizeof(u32) + 4); }

/* A copy of an input in the colour space asked for. */
static u32 *input(Fx *f, const WebNode *n, const char *name, int linear) {
    const char *ref = web_attr(n, name);
    const Image *im = NULL;
    u32 *px = blank(f);
    int alpha = ref && !strcmp(ref, "SourceAlpha");
    if (!ref) im = &f->v[f->n - 1]; /* the last result, or the drawing */
    else if (alpha || !strcmp(ref, "SourceGraphic")) im = &f->v[0];
    for (int i = f->n; ref && !im && i-- > 1;)
        if (f->v[i].name && !strcmp(f->v[i].name, ref)) im = &f->v[i];
    if (!im && ref && strncmp(ref, "Background", 10) && strcmp(ref, "FillPaint") && strcmp(ref, "StrokePaint")) im = &f->v[f->n - 1];
    if (!im) return px;
    memcpy(px, im->px, f->count * sizeof(*px));
    if (alpha) {
        for (size_t i = 0; i < f->count; i++) px[i] &= 0xFF000000u;
    } else {
        int is = im->linear;
        convert(f, px, &is, linear);
    }
    return px;
}

static float number(const WebNode *n, const char *name, float fallback) {
    float v;
    return svg_numbers(web_attr(n, name), &v, 1) ? v : fallback;
}
static void pair(const WebNode *n, const char *name, float v[2], float fallback) {
    int k = svg_numbers(web_attr(n, name), v, 2);
    if (k < 1) v[0] = fallback;
    if (k < 2) v[1] = v[0];
}
static int is(const WebNode *n, const char *name, const char *value) {
    const char *v = web_attr(n, name);
    return v && !strcmp(v, value);
}

static KPt shift(const Fx *f, float dx, float dy) {
    if (f->box_units) dx *= f->box.w, dy *= f->box.h;
    KPt d = {f->m.a * dx + f->m.c * dy, f->m.b * dx + f->m.d * dy};
    return d;
}

static u32 at(const Fx *f, const u32 *px, int x, int y) { return x < 0 || y < 0 || x >= f->w || y >= f->h ? 0 : px[(size_t)y * (size_t)f->w + (size_t)x]; }
static int channel(u32 c, int k) { return (int)(c >> k & 255); }
static u32 clamp255(float v) { return (u32)(K_CLAMP(v, 0, 255) + 0.5f); }

/* ---- the operations ----------------------------------------------------------------- */

static void offset(Fx *f, u32 *px, const u32 *in, float dx, float dy) {
    KPt d = shift(f, dx, dy);
    int x0 = (int)floorf(d.x + 0.5f), y0 = (int)floorf(d.y + 0.5f);
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) px[(size_t)y * (size_t)f->w + (size_t)x] = at(f, in, x - x0, y - y0);
}

static void composite(const WebNode *n, u32 *a, const u32 *b, size_t count) {
    const char *op = web_attr(n, "operator");
    float k[4] = {number(n, "k1", 0), number(n, "k2", 0), number(n, "k3", 0), number(n, "k4", 0) * 255};
    int arithmetic = op && !strcmp(op, "arithmetic"), lighter = op && !strcmp(op, "lighter");
    for (size_t i = 0; i < count; i++) {
        u32 p = a[i], q = b[i], pa = p >> 24, qa = q >> 24, o = 0;
        if (arithmetic || lighter) {
            u32 top = 255;
            for (int c = 24; c >= 0; c -= 8) {
                float v = (float)channel(p, c), w = (float)channel(q, c);
                u32 r = lighter ? clamp255(v + w) : clamp255(k[0] * v * w / 255 + k[1] * v + k[2] * w + k[3]);
                if (c == 24) top = r;
                o |= K_MIN(r, top) << c;
            }
        } else if (op && !strcmp(op, "in")) o = k_scale_px(p, qa);
        else if (op && !strcmp(op, "out")) o = k_scale_px(p, 255 - qa);
        else if (op && !strcmp(op, "atop")) o = k_scale_px(p, qa) + k_scale_px(q, 255 - pa);
        else if (op && !strcmp(op, "xor")) o = k_scale_px(p, 255 - qa) + k_scale_px(q, 255 - pa);
        else o = p + k_scale_px(q, 255 - pa);
        a[i] = o;
    }
}

static void color_matrix(const WebNode *n, u32 *px, size_t count) {
    float m[20], v = number(n, "values", 1);
    const char *type = web_attr(n, "type");
    memset(m, 0, sizeof(m));
    if (type && !strcmp(type, "saturate")) web_fx_color_matrix(FILTER_SATURATE, v, m);
    else if (type && !strcmp(type, "hueRotate")) web_fx_color_matrix(FILTER_HUE, number(n, "values", 0), m);
    else if (type && !strcmp(type, "luminanceToAlpha")) m[15] = 0.2125f, m[16] = 0.7154f, m[17] = 0.0721f;
    else if (svg_numbers(web_attr(n, "values"), m, 20) != 20) return;
    web_fx_matrix(px, (int)count, m, 0);
}

static void transfer(const WebNode *n, u32 *px, size_t count) {
    static const char *const names[] = {"fefuncr", "fefuncg", "fefuncb", "fefunca"};
    u8 c[4][256];
    for (int i = 0; i < 256; i++) c[0][i] = c[1][i] = c[2][i] = c[3][i] = (u8)i;
    for (const WebNode *k = n->first; k; k = k->next)
        for (int j = 0; k->name && j < 4; j++) {
            float v[64];
            if (strcmp(k->name, names[j])) continue;
            const char *type = web_attr(k, "type");
            int nv = svg_numbers(web_attr(k, "tablevalues"), v, 64);
            for (int i = 0; i < 256; i++) {
                float x = (float)i / 255, y = x;
                if (!type) break;
                if (!strcmp(type, "table") && nv > 1) {
                    int q = K_MIN((int)(x * (float)(nv - 1)), nv - 2);
                    y = v[q] + (x * (float)(nv - 1) - (float)q) * (v[q + 1] - v[q]);
                } else if (!strcmp(type, "discrete") && nv) {
                    y = v[K_MIN((int)(x * (float)nv), nv - 1)];
                } else if (!strcmp(type, "linear")) {
                    y = number(k, "slope", 1) * x + number(k, "intercept", 0);
                } else if (!strcmp(type, "gamma")) {
                    y = number(k, "amplitude", 1) * powf(x, number(k, "exponent", 1)) + number(k, "offset", 0);
                }
                c[j][i] = (u8)(K_CLAMP(y, 0, 1) * 255 + 0.5f);
            }
        }
    curves(px, count, c, c[3]);
}

static void blend(const WebNode *n, u32 *a, const u32 *b, size_t count) {
    static const char *const modes[] = {"normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "hard-light",
                                        "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity"};
    const char *mode = web_attr(n, "mode");
    int k = 0;
    for (int i = 0; mode && i < K_COUNT(modes); i++)
        if (!strcmp(mode, modes[i])) k = i;
    u32 *under = k_alloc(count * sizeof(*under) + 4);
    memcpy(under, b, count * sizeof(*under));
    k_blend_row(under, a, 0, NULL, NULL, (int)count, 255, (KBlend)k);
    memcpy(a, under, count * sizeof(*a));
    k_free(under);
}

/* Largest or smallest value around each pixel, one axis at a time. */
static void morphology(Fx *f, const WebNode *n, u32 *px) {
    float r[2];
    pair(n, "radius", r, 0);
    int grow = is(n, "operator", "dilate");
    if (f->box_units) r[0] *= f->box.w, r[1] *= f->box.h;
    u32 *tmp = blank(f);
    for (int axis = 0; axis < 2; axis++) {
        int d = (int)K_MIN(r[axis] * f->scale + 0.5f, 60), step = axis ? f->w : 1, len = axis ? f->h : f->w, lines = axis ? f->w : f->h, next = axis ? 1 : f->w;
        if (d < 1) continue;
        for (int l = 0; l < lines; l++)
            for (int i = 0; i < len; i++) {
                u32 best = grow ? 0 : 0xFFFFFFFFu;
                for (int k = i - d; k <= i + d; k++) {
                    u32 c = k < 0 || k >= len ? 0 : px[(size_t)l * (size_t)next + (size_t)k * (size_t)step], o = 0;
                    if (c == best) continue;
                    for (int q = 0; q < 32; q += 8) o |= (u32)(grow ? K_MAX(channel(c, q), channel(best, q)) : K_MIN(channel(c, q), channel(best, q))) << q;
                    best = o;
                }
                tmp[(size_t)l * (size_t)next + (size_t)i * (size_t)step] = best;
            }
        memcpy(px, tmp, f->count * sizeof(*px));
    }
    k_free(tmp);
}

static void displace(Fx *f, const WebNode *n, u32 *px, const u32 *map) {
    static const char names[] = "RGBA";
    static const int shift_of[] = {16, 8, 0, 24};
    const char *xs = web_attr(n, "xchannelselector"), *ys = web_attr(n, "ychannelselector");
    const char *a = xs && *xs ? strchr(names, *xs) : NULL, *b = ys && *ys ? strchr(names, *ys) : NULL;
    int cx = shift_of[a ? a - names : 3], cy = shift_of[b ? b - names : 3];
    float k = number(n, "scale", 0) * f->scale * (f->box_units ? sqrtf((f->box.w * f->box.w + f->box.h * f->box.h) / 2) : 1);
    u32 *in = blank(f);
    memcpy(in, px, f->count * sizeof(*px));
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) {
            size_t i = (size_t)y * (size_t)f->w + (size_t)x;
            u32 c = map[i], o = c >> 24;
            float u = cx == 24 ? (float)o / 255 : o ? (float)channel(c, cx) / (float)o : 0, v = cy == 24 ? (float)o / 255 : o ? (float)channel(c, cy) / (float)o : 0;
            px[i] = at(f, in, (int)floorf((float)x + k * (u - 0.5f) + 0.5f), (int)floorf((float)y + k * (v - 0.5f) + 0.5f));
        }
    k_free(in);
}

static void convolve(Fx *f, const WebNode *n, u32 *px) {
    float o[2], k[225], sum = 0;
    pair(n, "order", o, 3);
    int w = (int)o[0], h = (int)o[1];
    if (w < 1 || h < 1 || w > 15 || h > 15 || svg_numbers(web_attr(n, "kernelmatrix"), k, w * h) != w * h) return;
    for (int i = 0; i < w * h; i++) sum += k[i];
    float div = number(n, "divisor", sum), bias = number(n, "bias", 0) * 255;
    if (div == 0) div = 1;
    int tx = (int)number(n, "targetx", (float)(w / 2)), ty = (int)number(n, "targety", (float)(h / 2)), keep = is(n, "preservealpha", "true");
    const char *edge = web_attr(n, "edgemode");
    int mode = edge && !strcmp(edge, "none") ? 0 : edge && !strcmp(edge, "wrap") ? 2 : 1, unit = K_MAX((int)(f->scale + 0.5f), 1);
    u32 *in = blank(f);
    memcpy(in, px, f->count * sizeof(*px));
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) {
            float v[4] = {0, 0, 0, 0};
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++) {
                    int sx = x + (i - tx) * unit, sy = y + (j - ty) * unit;
                    if (mode == 1) sx = K_CLAMP(sx, 0, f->w - 1), sy = K_CLAMP(sy, 0, f->h - 1);
                    if (mode == 2) sx = (sx % f->w + f->w) % f->w, sy = (sy % f->h + f->h) % f->h;
                    u32 c = at(f, in, sx, sy);
                    float q = k[w * h - 1 - (j * w + i)];
                    for (int b = 0; b < 4; b++) v[b] += q * (float)channel(c, b * 8);
                }
            u32 *out = &px[(size_t)y * (size_t)f->w + (size_t)x], a = keep ? *out >> 24 : clamp255(v[3] / div + bias);
            *out = a << 24;
            for (int b = 0; b < 3; b++) *out |= K_MIN(clamp255(v[b] / div + bias * (float)a / 255), a) << (b * 8);
        }
    k_free(in);
}

/* ---- noise: the reference code of the specification -------------------------------------- */

typedef struct Noise { int lattice[514]; float g[4][514][2]; } Noise;

static void noise_init(Noise *t, long seed) {
    if (seed <= 0) seed = -(seed % 2147483646) + 1;
    if (seed > 2147483646) seed = 2147483646;
#define NEXT() (seed = 16807 * (seed % 127773) - 2836 * (seed / 127773), seed = seed <= 0 ? seed + 2147483647 : seed)
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 256; i++) {
            t->lattice[i] = i;
            for (int j = 0; j < 2; j++) t->g[k][i][j] = (float)(NEXT() % 512 - 256) / 256;
            float s = hypotf(t->g[k][i][0], t->g[k][i][1]);
            if (s > 0) t->g[k][i][0] /= s, t->g[k][i][1] /= s;
        }
    for (int i = 255; i > 0; i--) {
        int j = (int)(NEXT() % 256), k = t->lattice[i];
        t->lattice[i] = t->lattice[j];
        t->lattice[j] = k;
    }
#undef NEXT
    for (int i = 0; i < 258; i++) {
        t->lattice[256 + i] = t->lattice[i];
        for (int k = 0; k < 4; k++) memcpy(t->g[k][256 + i], t->g[k][i], sizeof(t->g[k][i]));
    }
}

static float noise_at(const Noise *t, int k, float x, float y, int wx, int wy, int px, int py) {
    float fx = floorf(x), fy = floorf(y), rx = x - fx, ry = y - fy;
    int x0 = (int)fx + 4096, y0 = (int)fy + 4096, x1 = x0 + 1, y1 = y0 + 1;
    if (wx) x0 -= x0 >= px ? wx : 0, x1 -= x1 >= px ? wx : 0;
    if (wy) y0 -= y0 >= py ? wy : 0, y1 -= y1 >= py ? wy : 0;
    x0 &= 255, x1 &= 255, y0 &= 255, y1 &= 255;
    int i = t->lattice[x0], j = t->lattice[x1];
    const float *a = t->g[k][t->lattice[i + y0]], *b = t->g[k][t->lattice[j + y0]], *c = t->g[k][t->lattice[i + y1]], *d = t->g[k][t->lattice[j + y1]];
    float sx = rx * rx * (3 - 2 * rx), sy = ry * ry * (3 - 2 * ry);
    float u = rx * a[0] + ry * a[1], v = (rx - 1) * b[0] + ry * b[1], top = u + sx * (v - u);
    u = rx * c[0] + (ry - 1) * c[1], v = (rx - 1) * d[0] + (ry - 1) * d[1];
    float low = u + sx * (v - u);
    return top + sy * (low - top);
}

static void turbulence(Fx *f, const WebNode *n, u32 *px) {
    float freq[2];
    pair(n, "basefrequency", freq, 0);
    int octaves = (int)K_CLAMP(number(n, "numoctaves", 1), 0, 9), fractal = is(n, "type", "fractalNoise"), stitch = is(n, "stitchtiles", "stitch");
    KMat inv;
    if (!k_mat_invert(f->m, &inv)) return;
    if (stitch) /* a whole number of waves in the region */
        for (int i = 0; i < 2; i++) {
            float room = i ? f->region.h : f->region.w, lo = floorf(room * freq[i]) / room, hi = ceilf(room * freq[i]) / room;
            if (freq[i] > 0) freq[i] = lo > 0 && freq[i] / lo < hi / freq[i] ? lo : hi;
        }
    Noise *t = k_alloc(sizeof(*t));
    noise_init(t, (long)number(n, "seed", 0));
    for (int y = 0; y < f->h && !web_painter_stop(f->p); y++)
        for (int x = 0; x < f->w; x++) {
            KPt q = k_mat_apply(inv, (float)(x + f->at.x0) + 0.5f, (float)(y + f->at.y0) + 0.5f);
            u32 c[4];
            for (int k = 0; k < 4; k++) {
                float sum = 0, u = q.x * freq[0], v = q.y * freq[1], ratio = 1;
                int wx = stitch ? (int)(f->region.w * freq[0] + 0.5f) : 0, wy = stitch ? (int)(f->region.h * freq[1] + 0.5f) : 0;
                int ex = (int)(f->region.x * freq[0]) + 4096 + wx, ey = (int)(f->region.y * freq[1]) + 4096 + wy;
                for (int o = 0; o < octaves; o++) {
                    float a = noise_at(t, k, u, v, wx, wy, ex, ey);
                    sum += (fractal ? a : fabsf(a)) / ratio;
                    u *= 2, v *= 2, ratio *= 2;
                    if (stitch) wx *= 2, wy *= 2, ex = 2 * ex - 4096, ey = 2 * ey - 4096;
                }
                c[k] = clamp255((fractal ? (sum + 1) / 2 : sum) * 255);
            }
            px[(size_t)y * (size_t)f->w + (size_t)x] = k_premul(c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2]);
        }
    k_free(t);
}

/* ---- light ----------------------------------------------------------------------------------- */

static void light(Fx *f, const WebNode *n, u32 *px, int specular, int linear) {
    const WebNode *l = n->first;
    while (l && (!l->name || (strcmp(l->name, "fedistantlight") && strcmp(l->name, "fepointlight") && strcmp(l->name, "fespotlight")))) l = l->next;
    u32 *in = blank(f), color = web_color(n->style->lighting_color, n->style);
    memcpy(in, px, f->count * sizeof(*px));
    memset(px, 0, f->count * sizeof(*px));
    if (l) {
        float depth = number(n, "surfacescale", 1), k = number(n, specular ? "specularconstant" : "diffuseconstant", 1), e = K_CLAMP(number(n, "specularexponent", 1), 1, 128);
        float pos[3] = {number(l, "x", 0), number(l, "y", 0), number(l, "z", 0) * f->scale}, to[3] = {number(l, "pointsatx", 0), number(l, "pointsaty", 0), number(l, "pointsatz", 0) * f->scale};
        float az = number(l, "azimuth", 0) * (float)K_PI / 180, el = number(l, "elevation", 0) * (float)K_PI / 180, focus = number(l, "specularexponent", 1), cone = number(l, "limitingconeangle", 90);
        KPt a = k_mat_apply(f->m, pos[0], pos[1]), b = k_mat_apply(f->m, to[0], to[1]);
        int distant = l->name[2] == 'd', spot = l->name[2] == 's';
        float axis[3] = {b.x - a.x, b.y - a.y, to[2] - pos[2]}, len = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), rgb[3];
        for (int i = 0; i < 3; i++) {
            axis[i] = len > 0 ? axis[i] / len : 0;
            rgb[i] = (float)channel(color, 16 - 8 * i) / 255;
            if (linear) rgb[i] = to_linear(rgb[i]);
        }
        for (int y = 0; y < f->h; y++)
            for (int x = 0; x < f->w; x++) {
#define A(i, j) ((float)(at(f, in, K_CLAMP(x + (i), 0, f->w - 1), K_CLAMP(y + (j), 0, f->h - 1)) >> 24) / 255)
                float nx = -depth * f->scale * (A(1, -1) + 2 * A(1, 0) + A(1, 1) - A(-1, -1) - 2 * A(-1, 0) - A(-1, 1)) / 4;
                float ny = -depth * f->scale * (A(-1, 1) + 2 * A(0, 1) + A(1, 1) - A(-1, -1) - 2 * A(0, -1) - A(1, -1)) / 4, nl = sqrtf(nx * nx + ny * ny + 1);
                float v[3] = {cosf(az) * cosf(el), sinf(az) * cosf(el), sinf(el)}, s = 1;
                if (!distant) {
                    v[0] = a.x - (float)(x + f->at.x0), v[1] = a.y - (float)(y + f->at.y0), v[2] = pos[2] - depth * f->scale * A(0, 0);
                    float d = K_MAX(sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 1e-6f);
                    v[0] /= d, v[1] /= d, v[2] /= d;
                }
#undef A
                if (spot) {
                    float c = -(v[0] * axis[0] + v[1] * axis[1] + v[2] * axis[2]);
                    s = c <= 0 || c < cosf(cone * (float)K_PI / 180) ? 0 : powf(c, focus);
                }
                if (specular) {
                    float h = sqrtf(v[0] * v[0] + v[1] * v[1] + (v[2] + 1) * (v[2] + 1)), dot = h > 0 ? (nx * v[0] + ny * v[1] + v[2] + 1) / (nl * h) : 0;
                    s *= dot > 0 ? k * powf(dot, e) : 0;
                } else {
                    s *= k * K_MAX((nx * v[0] + ny * v[1] + v[2]) / nl, 0);
                }
                u32 c[3], top = 0;
                for (int i = 0; i < 3; i++) c[i] = clamp255(s * rgb[i] * 255), top = K_MAX(top, c[i]);
                px[(size_t)y * (size_t)f->w + (size_t)x] = (specular ? top : 255u) << 24 | c[0] << 16 | c[1] << 8 | c[2];
            }
    }
    k_free(in);
}

/* ---- the chain ---------------------------------------------------------------------------------- */

static void keep_inside(Fx *f, u32 *px, RectF r) {
    RectF in = r;
    KRect k = web_device_rect(f->p, in);
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++)
            if (x + f->at.x0 < k.x0 || x + f->at.x0 >= k.x1 || y + f->at.y0 < k.y0 || y + f->at.y0 >= k.y1) px[(size_t)y * (size_t)f->w + (size_t)x] = 0;
}

static void picture(Fx *f, const WebNode *n, u32 *px, RectF r) {
    const char *ref = svg_href(n);
    const WebNode *el = ref && *ref == '#' ? svg_find(f->s.d, ref) : NULL;
    KCanvas c, *old = f->p->c;
    if (!ref) return;
    k_canvas_init(&c, px, f->w, f->at.x0, f->at.y0, f->w, f->h);
    f->p->c = &c;
    f->p->depth += 10;
    if (el) svg_element(&f->s, el, f->m);
    else svg_picture(&f->s, ref, r, n, f->m);
    f->p->depth -= 10;
    f->p->c = old;
    k_canvas_done(&c);
}

static void tile(Fx *f, u32 *px, RectF from) {
    KRect k = web_device_rect(f->p, from);
    int w = k.x1 - k.x0, h = k.y1 - k.y0;
    if (w < 1 || h < 1) return;
    u32 *in = blank(f);
    memcpy(in, px, f->count * sizeof(*px));
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) {
            int u = (x + f->at.x0 - k.x0) % w, v = (y + f->at.y0 - k.y0) % h;
            px[(size_t)y * (size_t)f->w + (size_t)x] = at(f, in, (u + w) % w + k.x0 - f->at.x0, (v + h) % h + k.y0 - f->at.y0);
        }
    k_free(in);
}

void web_svg_filter(Painter *p, const char *ref, KCanvas *l, KMat m, RectF box) {
    const WebNode *n = svg_find(p->d, ref);
    if (!n || !n->style || strcmp(n->name, "filter") || p->depth > WEB_MAX_NESTING) return;
    Fx *f = k_alloc(sizeof(*f));
    KMat was = p->m;
    f->p = p;
    f->s.p = p;
    f->s.d = p->d;
    f->s.vw = p->vw > 0 ? p->vw : box.w;
    f->s.vh = p->vh > 0 ? p->vh : box.h;
    f->m = p->m = m;
    f->scale = k_mat_scale(m);
    f->at = l->area;
    f->w = l->area.x1 - l->area.x0;
    f->h = l->area.y1 - l->area.y0;
    f->count = (size_t)f->w * (size_t)f->h;
    f->box = box;
    const char *units = web_attr(n, "primitiveunits");
    f->box_units = units && !strcmp(units, "objectBoundingBox");
    f->region = svg_region(&f->s, n, "filterunits", box, -0.1f, -0.1f, 1.2f, 1.2f);
    f->v[0].px = blank(f);
    memcpy(f->v[0].px, l->px, f->count * sizeof(u32));
    keep_inside(f, f->v[0].px, f->region);
    f->n = 1;
    RectF last = f->region;
    for (const WebNode *q = n->first; q && f->n <= MAX_STEPS; q = q->next) {
        if (!q->name || !q->style || strncmp(q->name, "fe", 2) || !svg_spend(p, 200) || web_painter_stop(p)) continue;
        const char *t = q->name + 2;
        int linear = !q->style->filter_srgb;
        u32 flood = web_color(q->style->flood_color, q->style), *px, *other = NULL;
        flood = (flood & 0xFFFFFF) | (u32)((float)(flood >> 24) * q->style->flood_opacity + 0.5f) << 24;
        RectF r = f->region;
        if (web_attr(q, "x") || web_attr(q, "y") || web_attr(q, "width") || web_attr(q, "height")) {
            r = svg_region(&f->s, q, "primitiveunits", box, 0, 0, 1, 1);
            if (!f->box_units) {
                r.x = svg_len(&f->s, q, "x", f->s.vw, f->region.x), r.y = svg_len(&f->s, q, "y", f->s.vh, f->region.y);
                r.w = svg_len(&f->s, q, "width", f->s.vw, f->region.w), r.h = svg_len(&f->s, q, "height", f->s.vh, f->region.h);
            }
        }
        int made = !strcmp(t, "flood") || !strcmp(t, "image") || !strcmp(t, "turbulence") || !strcmp(t, "merge");
        if (!strcmp(t, "flood") || !strcmp(t, "image")) linear = 0;
        px = made ? blank(f) : input(f, q, "in", linear);
        if (!strcmp(t, "gaussianblur")) {
            float d[2];
            pair(q, "stddeviation", d, 0);
            if (f->box_units) d[0] *= box.w, d[1] *= box.h;
            web_fx_blur(px, f->w, f->h, K_CLAMP(d[0] * f->scale, 0, 500), K_CLAMP(d[1] * f->scale, 0, 500));
        } else if (!strcmp(t, "offset")) {
            other = px;
            px = blank(f);
            offset(f, px, other, number(q, "dx", 0), number(q, "dy", 0));
        } else if (!strcmp(t, "flood")) {
            for (size_t i = 0; i < f->count; i++) px[i] = k_premul(flood);
        } else if (!strcmp(t, "composite")) {
            composite(q, px, other = input(f, q, "in2", linear), f->count);
        } else if (!strcmp(t, "merge")) {
            for (const WebNode *k = q->first; k; k = k->next) {
                if (!k->name || strcmp(k->name, "femergenode") || !svg_spend(p, 100)) continue;
                u32 *in = input(f, k, "in", linear);
                for (size_t i = 0; i < f->count; i++) px[i] = in[i] + k_scale_px(px[i], 255 - (in[i] >> 24));
                k_free(in);
            }
        } else if (!strcmp(t, "colormatrix")) {
            color_matrix(q, px, f->count);
        } else if (!strcmp(t, "componenttransfer")) {
            transfer(q, px, f->count);
        } else if (!strcmp(t, "blend")) {
            blend(q, px, other = input(f, q, "in2", linear), f->count);
        } else if (!strcmp(t, "dropshadow")) {
            float d[2];
            KPt o = shift(f, number(q, "dx", 2), number(q, "dy", 2));
            pair(q, "stddeviation", d, 2);
            if (linear) {
                u8 c[3];
                for (int i = 0; i < 3; i++) c[i] = (u8)(to_linear((float)channel(flood, 8 * i) / 255) * 255 + 0.5f);
                flood = (flood & 0xFF000000u) | (u32)c[2] << 16 | (u32)c[1] << 8 | c[0];
            }
            web_fx_shadow(px, f->w, f->h, o.x, o.y, K_CLAMP(d[0] * f->scale * (f->box_units ? box.w : 1), 0, 500), flood);
        } else if (!strcmp(t, "morphology")) {
            morphology(f, q, px);
        } else if (!strcmp(t, "displacementmap")) {
            displace(f, q, px, other = input(f, q, "in2", linear));
        } else if (!strcmp(t, "convolvematrix")) {
            convolve(f, q, px);
        } else if (!strcmp(t, "turbulence")) {
            turbulence(f, q, px);
        } else if (!strcmp(t, "diffuselighting") || !strcmp(t, "specularlighting")) {
            light(f, q, px, *t == 's', linear);
        } else if (!strcmp(t, "image")) {
            picture(f, q, px, r);
        } else if (!strcmp(t, "tile")) {
            tile(f, px, last);
        }
        k_free(other);
        keep_inside(f, px, r);
        last = r;
        Image *im = &f->v[f->n++];
        im->px = px;
        im->linear = linear;
        im->name = web_attr(q, "result");
    }
    Image *end = &f->v[f->n - 1];
    if (f->n == 1) memset(end->px, 0, f->count * sizeof(u32)); /* an empty filter hides the drawing */
    convert(f, end->px, &end->linear, 0);
    memcpy(l->px, end->px, f->count * sizeof(u32));
    for (int i = 0; i < f->n; i++) k_free(f->v[i].px);
    p->m = was;
    k_free(f);
}
