/*
 * IW44: wavelet pictures. Coefficients live in 32x32 blocks, split in 64
 * buckets of 16 from coarse to fine, and are refined bit plane by bit plane
 * with contexts taken from the buckets already known.
 */
#include "djvu.h"
#include "zp.h"

enum { ZERO = 1, ACTIVE = 2, FRESH = 4, UNKNOWN = 8 }; /* states of a coefficient, or'ed for a bucket */

typedef struct Plane {
    int w, h, bw, bh, nblocks;
    int16_t *coef; /* 1024 per block */
    u8 *used;      /* 64 per block: the bucket has something */
    int quant_lo[16], quant_hi[10];
    int band, bit;
    ZpCtx start[32], bucket[10][8], mantissa, root;
} Plane;

struct Iw {
    int w, h;
    int color, chroma_delay, chroma_half;
    int slices, serial;
    Plane *plane[3]; /* Y, Cb, Cr */
};

static const struct { u8 first, count; } bands[10] = {{0, 1},  {1, 1},  {2, 1},   {3, 1},   {4, 4},
                                                      {8, 4}, {12, 4}, {16, 16}, {32, 16}, {48, 16}};

static void plane_free(Plane *p) {
    if (!p) return;
    k_free(p->coef), k_free(p->used);
    k_free(p);
}

static Plane *plane_new(int w, int h) {
    static const int steps[16] = {0x4000,  0x8000,  0x8000,  0x10000, 0x10000, 0x10000, 0x20000, 0x20000,
                                  0x20000, 0x40000, 0x40000, 0x40000, 0x80000, 0x40000, 0x40000, 0x80000};
    Plane *p = k_alloc(sizeof(*p));
    p->w = w, p->h = h;
    p->bw = (w + 31) & ~31, p->bh = (h + 31) & ~31;
    p->nblocks = (p->bw / 32) * (p->bh / 32);
    p->coef = k_try_alloc((size_t)p->nblocks * 1024 * sizeof(int16_t));
    p->used = k_try_alloc((size_t)p->nblocks * 64);
    if (!p->coef || !p->used) {
        plane_free(p);
        return NULL;
    }
    for (int i = 0; i < 4; i++) p->quant_lo[i] = steps[i];
    for (int i = 4; i < 16; i++) p->quant_lo[i] = steps[3 + i / 4];
    for (int i = 1; i < 10; i++) p->quant_hi[i] = steps[6 + i];
    p->bit = 1;
    return p;
}

/* One band of one block, one bit plane deeper. `lo` gives the states of band 0
 * before the slice (coefficients whose step is out of range take no part). */
static void decode_bucket_group(Plane *p, Zp *z, int block, const u8 lo[16]) {
    int band = p->band, first = bands[band].first, count = bands[band].count;
    int16_t *coef = p->coef + (size_t)block * 1024;
    u8 *used = p->used + (size_t)block * 64, state[16], cs[16][16];
    int all = 0;
    for (int b = 0; b < count; b++) {
        const int16_t *c = coef + (first + b) * 16;
        int st = 0;
        if (band == 0) {
            for (int i = 0; i < 16; i++) st |= cs[0][i] = lo[i] == ZERO ? ZERO : c[i] ? ACTIVE : UNKNOWN;
        } else if (!used[first + b]) {
            st = UNKNOWN;
            memset(cs[b], UNKNOWN, 16);
        } else {
            for (int i = 0; i < 16; i++) st |= cs[b][i] = c[i] ? ACTIVE : UNKNOWN;
        }
        state[b] = (u8)st;
        all |= st;
    }
    if (count < 16 || (all & ACTIVE)) all |= FRESH;
    else if ((all & UNKNOWN) && zp_decode(z, &p->root)) all |= FRESH;

    if (all & FRESH) { /* which buckets get new coefficients */
        for (int b = 0; b < count; b++) {
            if (!(state[b] & UNKNOWN)) continue;
            int ctx = 0;
            if (band > 0) { /* the four parents of this bucket, one scale coarser */
                const int16_t *q = coef + (first + b) * 4;
                ctx = (q[0] != 0) + (q[1] != 0) + (q[2] != 0);
                if (ctx < 3 && q[3]) ctx++;
            }
            if (all & ACTIVE) ctx |= 4;
            if (zp_decode(z, &p->bucket[band][ctx])) state[b] |= FRESH;
        }
        for (int b = 0; b < count; b++) {
            if (!(state[b] & FRESH)) continue;
            int16_t *c = coef + (first + b) * 16;
            int left = 0, step = p->quant_hi[band];
            used[first + b] = 1;
            for (int i = 0; i < 16; i++) left += (cs[b][i] & UNKNOWN) != 0;
            for (int i = 0; i < 16; i++) {
                if (!(cs[b][i] & UNKNOWN)) continue;
                if (band == 0) step = p->quant_lo[i];
                int ctx = K_MIN(left, 7) | (state[b] & ACTIVE ? 8 : 0);
                if (zp_decode(z, &p->start[ctx])) {
                    int half = step >> 1, v = step + half - (half >> 2);
                    cs[b][i] |= FRESH;
                    c[i] = (int16_t)(zp_iw_bit(z) ? -v : v);
                    left = 0;
                } else if (left > 0) left--;
            }
        }
    }
    if (!(all & ACTIVE)) return;
    for (int b = 0; b < count; b++) { /* one more bit for the ones already known */
        if (!(state[b] & ACTIVE)) continue;
        int16_t *c = coef + (first + b) * 16;
        int step = p->quant_hi[band];
        for (int i = 0; i < 16; i++) {
            if (!(cs[b][i] & ACTIVE)) continue;
            if (band == 0) step = p->quant_lo[i];
            int v = c[i] < 0 ? -c[i] : c[i], up;
            if (v <= 3 * step) {
                v += step >> 2;
                up = zp_decode(z, &p->mantissa);
            } else up = zp_iw_bit(z);
            v += up ? step >> 1 : (step >> 1) - step;
            c[i] = (int16_t)(c[i] < 0 ? -v : v);
        }
    }
}

static int in_range(int step) { return step > 0 && step < 0x8000; }

/* Returns 0 once every bit plane has been read. */
static int decode_slice(Plane *p, Zp *z, const volatile long *cancel) {
    if (p->bit < 0) return 0;
    u8 lo[16];
    int active = p->band && in_range(p->quant_hi[p->band]);
    for (int i = 0; i < 16; i++) {
        lo[i] = in_range(p->quant_lo[i]) ? UNKNOWN : ZERO;
        if (!p->band && lo[i] == UNKNOWN) active = 1;
    }
    for (int b = 0; active && b < p->nblocks; b++) {
        if (zp_eof(z) || (cancel && !(b & 63) && *cancel)) return 0;
        decode_bucket_group(p, z, b, lo);
    }
    p->quant_hi[p->band] >>= 1;
    if (!p->band)
        for (int i = 0; i < 16; i++) p->quant_lo[i] >>= 1;
    if (++p->band == 10) {
        p->band = 0;
        p->bit++;
        if (!p->quant_hi[9]) p->bit = -1;
    }
    return p->bit >= 0;
}

Iw *iw_new(void) { return k_alloc(sizeof(Iw)); }

void iw_free(Iw *o) {
    if (!o) return;
    for (int i = 0; i < 3; i++) plane_free(o->plane[i]);
    k_free(o);
}

int iw_chunk(Iw *o, const u8 *d, size_t n, const volatile long *cancel) {
    if (n < 2 || d[0] != o->serial) return 0;
    int target = o->slices + d[1];
    size_t at = 2;
    if (!o->serial) {
        if (n < 8) return 0;
        int major = d[2], minor = d[3];
        o->w = k_be16(d + 4), o->h = k_be16(d + 6);
        at = 8;
        o->color = !(major & 0x80);
        o->chroma_half = 1;
        if (minor >= 2 && n > 8) {
            o->chroma_delay = d[8] & 0x7F;
            o->chroma_half = !(d[8] & 0x80);
            at = 9;
        }
        if ((major & 0x7F) != 1 || o->w < 1 || o->h < 1 || (i64)o->w * o->h > 1 << 27) return 0;
        for (int i = 0; i < (o->color ? 3 : 1); i++)
            if (!(o->plane[i] = plane_new(o->w, o->h))) return 0;
    }
    o->serial++;
    Zp z;
    zp_init(&z, d + at, n - at);
    for (int more = 1; more && o->slices < target; o->slices++) {
        more = decode_slice(o->plane[0], &z, cancel);
        if (o->color && o->chroma_delay <= o->slices) {
            more |= decode_slice(o->plane[1], &z, cancel);
            more |= decode_slice(o->plane[2], &z, cancel);
        }
        if (zp_eof(&z) || (cancel && *cancel)) return 0;
    }
    return 1;
}

/* ---- reconstruction ------------------------------------------------------ */

/* Undoes one level of the lifting along `n` samples `s` apart, for `lanes`
 * neighbouring lines `lane` apart. Even samples first, from the odd ones; then
 * the odd ones from the restored even ones. */
static void lift(int16_t *p, int n, ptrdiff_t s, int lanes, ptrdiff_t lane) {
#define EACH for (int i = 0; i < lanes; i++, q += lane)
    for (int k = 0; k < n; k += 2) {
        int16_t *q = p + k * s;
        int l1 = k >= 1, l3 = k >= 3, r1 = k + 1 < n, r3 = k + 3 < n;
        if (l3 && r3) EACH {
            int a = q[-s] + q[s], b = q[-3 * s] + q[3 * s];
            q[0] = (int16_t)(q[0] - ((9 * a - b + 16) >> 5));
        } else EACH {
            int a = (l1 ? q[-s] : 0) + (r1 ? q[s] : 0), b = (l3 ? q[-3 * s] : 0) + (r3 ? q[3 * s] : 0);
            q[0] = (int16_t)(q[0] - ((9 * a - b + 16) >> 5));
        }
    }
    for (int k = 1; k < n; k += 2) {
        int16_t *q = p + k * s;
        if (k >= 3 && k + 3 < n) EACH {
            int a = q[-s] + q[s], b = q[-3 * s] + q[3 * s];
            q[0] = (int16_t)(q[0] + ((9 * a - b + 8) >> 4));
        } else {
            ptrdiff_t r = k + 1 < n ? s : -s;
            EACH q[0] = (int16_t)(q[0] + ((q[-s] + q[r] + 1) >> 1));
        }
    }
#undef EACH
}

/* `last` is the finest scale to undo: 2 leaves a half resolution picture on
 * the even samples. The result is bw x bh; the caller frees it. */
static int16_t *plane_samples(const Plane *p, int last) {
    int16_t *out = k_try_alloc((size_t)p->bw * (size_t)p->bh * sizeof(int16_t));
    if (!out) return NULL;
    u16 where[1024]; /* row << 8 | column: the bits of the index, interleaved and reversed */
    for (int i = 0; i < 1024; i++) {
        int x = 0, y = 0;
        for (int b = 0; b < 5; b++) x |= (i >> (2 * b) & 1) << (4 - b), y |= (i >> (2 * b + 1) & 1) << (4 - b);
        where[i] = (u16)(y << 8 | x);
    }
    int across = p->bw / 32;
    for (int b = 0; b < p->nblocks; b++) {
        int16_t *to = out + (size_t)(b / across) * 32 * (size_t)p->bw + (size_t)(b % across) * 32;
        for (int k = 0; k < 64; k++) {
            if (!p->used[(size_t)b * 64 + (size_t)k]) continue;
            const int16_t *c = p->coef + (size_t)b * 1024 + k * 16;
            for (int i = 0; i < 16; i++) to[(where[k * 16 + i] >> 8) * p->bw + (where[k * 16 + i] & 31)] = c[i];
        }
    }
    for (int s = 16; s >= last; s >>= 1) {
        int nx = (p->w - 1) / s + 1, ny = (p->h - 1) / s + 1;
        lift(out, ny, (ptrdiff_t)s * p->bw, nx, s);
        for (int y = 0; y < ny; y++) lift(out + (size_t)y * (size_t)s * (size_t)p->bw, nx, s, 1, 0);
    }
    return out;
}

static int sample8(int v) {
    v = (v + 32) >> 6;
    return K_CLAMP(v, -128, 127);
}

int iw_image(Iw *o, Pix *out) {
    int16_t *s[3] = {NULL, NULL, NULL};
    if (!o->plane[0]) return 0;
    int w = o->w, h = o->h, half = o->color && o->chroma_half, color = o->color;
    u32 *px = k_try_alloc((size_t)w * (size_t)h * 4);
    s[0] = px ? plane_samples(o->plane[0], 1) : NULL;
    if (!s[0]) {
        k_free(px);
        return 0;
    }
    for (int i = 1; i < 3 && color; i++)
        if (!(s[i] = plane_samples(o->plane[i], half ? 2 : 1))) color = 0;
    size_t bw = (size_t)o->plane[0]->bw;
    for (int y = 0; y < h; y++) {
        u32 *row = px + (size_t)(h - 1 - y) * (size_t)w; /* the format starts at the bottom */
        const int16_t *l = s[0] + (size_t)y * bw;
        size_t cy = (size_t)(half ? y & ~1 : y) * bw;
        for (int x = 0; x < w; x++) {
            int v = sample8(l[x]), r, g, b;
            if (color) {
                size_t c = cy + (size_t)(half ? x & ~1 : x);
                int cb = sample8(s[1][c]), cr = sample8(s[2][c]);
                int t = v + 128 - (cb >> 2), e = cr + (cr >> 1);
                r = v + 128 + e;
                g = t - (e >> 1);
                b = t + (cb << 1);
                r = K_CLAMP(r, 0, 255), g = K_CLAMP(g, 0, 255), b = K_CLAMP(b, 0, 255);
            } else r = g = b = o->color ? v + 128 : 127 - v; /* gray pictures code darkness */
            row[x] = 0xFF000000 | (u32)r << 16 | (u32)g << 8 | (u32)b;
        }
    }
    for (int i = 0; i < 3; i++) k_free(s[i]);
    out->w = w, out->h = h, out->px = px;
    return 1;
}
