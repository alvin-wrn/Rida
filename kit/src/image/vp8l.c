/* VP8L, the lossless format of WebP (RFC 9649, section 3). */
#include "io/lsbits.h"
#include "vp8.h"

#include <stdlib.h>

enum { PREDICT, CROSS_COLOR, SUBTRACT_GREEN, PALETTE };

typedef struct Transform {
    int type, bits, w; /* w: width of the picture it gives back */
    int colors;
    u32 *data;
} Transform;

typedef struct Group { KCode green, red, blue, alpha, dist; } Group;

typedef struct Lossless {
    KBits b;
    KArena mem;
} Lossless;

static int blocks(int size, int bits) { return (size + (1 << bits) - 1) >> bits; }

/* ---- entropy coding ------------------------------------------------------------ */

static int read_code(Lossless *z, int alphabet, KCode *c) {
    static const u8 order[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    static const u8 extra[3] = {2, 3, 7}, least[3] = {3, 3, 11};
    u8 len[256 + 24 + 2048], small[19] = {0};
    KBits *b = &z->b;
    memset(len, 0, (size_t)K_MAX(alphabet, 256));
    if (k_bits_take(b, 1)) { /* one or two symbols */
        int two = (int)k_bits_take(b, 1), wide = (int)k_bits_take(b, 1);
        len[k_bits_take(b, wide ? 8 : 1)] = 1;
        if (two) len[k_bits_take(b, 8)] = 1;
        return k_code_build(c, &z->mem, len, alphabet);
    }
    int n = (int)k_bits_take(b, 4) + 4, left = alphabet, before = 8;
    for (int i = 0; i < n; i++) small[order[i]] = (u8)k_bits_take(b, 3);
    if (k_bits_take(b, 1)) {
        int bits = 2 + 2 * (int)k_bits_take(b, 3);
        left = 2 + (int)k_bits_take(b, bits);
        if (left > alphabet) return 0;
    }
    KCode lens;
    if (!k_code_build(&lens, &z->mem, small, 19)) return 0;
    for (int at = 0; at < alphabet && left--;) {
        int s = k_code_read(b, &lens);
        if (s < 16) {
            len[at++] = (u8)s;
            if (s) before = s;
            continue;
        }
        int run = least[s - 16] + (int)k_bits_take(b, extra[s - 16]);
        if (run > alphabet - at) return 0;
        memset(len + at, s == 16 ? before : 0, (size_t)run);
        at += run;
    }
    return !k_bits_done(b) && k_code_build(c, &z->mem, len, alphabet);
}

static int read_number(KBits *b, int symbol) { /* lengths and distances */
    if (symbol < 4) return symbol + 1;
    int extra = (symbol - 2) >> 1;
    return ((2 + (symbol & 1)) << extra) + (int)k_bits_take(b, extra) + 1;
}

/* The first distances are places near by: row above in the high half, and in
 * the low one 8 minus the column to the left. */
static int distance(int code, int w) {
    static const u8 near_by[120] = {
        0x18, 0x07, 0x17, 0x19, 0x28, 0x06, 0x27, 0x29, 0x16, 0x1a, 0x26, 0x2a, 0x38, 0x05, 0x37, 0x39, 0x15, 0x1b, 0x36, 0x3a,
        0x25, 0x2b, 0x48, 0x04, 0x47, 0x49, 0x14, 0x1c, 0x35, 0x3b, 0x46, 0x4a, 0x24, 0x2c, 0x58, 0x45, 0x4b, 0x34, 0x3c, 0x03,
        0x57, 0x59, 0x13, 0x1d, 0x56, 0x5a, 0x23, 0x2d, 0x44, 0x4c, 0x55, 0x5b, 0x33, 0x3d, 0x68, 0x02, 0x67, 0x69, 0x12, 0x1e,
        0x66, 0x6a, 0x22, 0x2e, 0x54, 0x5c, 0x43, 0x4d, 0x65, 0x6b, 0x32, 0x3e, 0x78, 0x01, 0x77, 0x79, 0x53, 0x5d, 0x11, 0x1f,
        0x64, 0x6c, 0x42, 0x4e, 0x76, 0x7a, 0x21, 0x2f, 0x75, 0x7b, 0x31, 0x3f, 0x63, 0x6d, 0x52, 0x5e, 0x00, 0x74, 0x7c, 0x41,
        0x4f, 0x10, 0x20, 0x62, 0x6e, 0x30, 0x73, 0x7d, 0x51, 0x5f, 0x40, 0x72, 0x7e, 0x61, 0x6f, 0x50, 0x71, 0x7f, 0x60, 0x70};
    if (code > 120) return code - 120;
    int v = near_by[code - 1], d = (v >> 4) * w + 8 - (v & 15);
    return K_MAX(d, 1);
}

/* Reads a picture: the main one (`top`) or one of those that describe it. */
static u32 *read_pixels(Lossless *z, int w, int h, int top) {
    KBits *b = &z->b;
    int cache_bits = 0, ngroups = 1, bits = 0, mw = 0;
    u32 *meta = NULL, *cache = NULL, *out = NULL;
    if (k_bits_take(b, 1)) {
        cache_bits = (int)k_bits_take(b, 4);
        if (cache_bits < 1 || cache_bits > 11) return NULL;
    }
    if (top && k_bits_take(b, 1)) {
        bits = (int)k_bits_take(b, 3) + 2;
        mw = blocks(w, bits);
        int mh = blocks(h, bits);
        meta = read_pixels(z, mw, mh, 0);
        if (!meta) return NULL;
        for (int i = 0; i < mw * mh; i++) {
            meta[i] = meta[i] >> 8 & 0xFFFF;
            ngroups = K_MAX(ngroups, (int)meta[i] + 1);
        }
    }
    int ok = !k_bits_done(b);
    Group *groups = ok ? k_arena_alloc(&z->mem, (size_t)ngroups * sizeof(*groups)) : NULL;
    for (int i = 0; i < ngroups && ok; i++) {
        Group *g = &groups[i];
        ok = read_code(z, 256 + 24 + (cache_bits ? 1 << cache_bits : 0), &g->green) && read_code(z, 256, &g->red) &&
             read_code(z, 256, &g->blue) && read_code(z, 256, &g->alpha) && read_code(z, 40, &g->dist);
    }
    if (ok) out = k_try_alloc((size_t)w * (size_t)h * sizeof(u32));
    if (!out) goto done;
    if (cache_bits) cache = k_alloc(sizeof(u32) << cache_bits);

    const Group *g = groups;
    u32 *p = out, *end = out + (size_t)w * (size_t)h;
    int x = 0, y = 0, mask = meta ? (1 << bits) - 1 : -1;
#define REMEMBER(v) if (cache) cache[((v) * 0x1E35A7BDu) >> (32 - cache_bits)] = (v)
    while (p < end) {
        if (meta && !(x & mask)) g = &groups[meta[(y >> bits) * mw + (x >> bits)]];
        int s = k_code_read(b, &g->green);
        if (s >= 256 && s < 280) {
            int len = read_number(b, s - 256), d = distance(read_number(b, k_code_read(b, &g->dist)), w);
            if (d > p - out || k_bits_done(b)) break;
            if (len > end - p) len = (int)(end - p);
            for (int i = 0; i < len; i++, p++) {
                *p = p[-d];
                REMEMBER(*p);
            }
            x += len;
            y += x / w;
            x %= w;
            if (meta && p < end) g = &groups[meta[(y >> bits) * mw + (x >> bits)]];
            continue;
        }
        if (s >= 280) {
            *p = cache[s - 280]; /* the code only has these with a cache */
        } else {
            u32 red = (u32)k_code_read(b, &g->red), blue = (u32)k_code_read(b, &g->blue), alpha = (u32)k_code_read(b, &g->alpha);
            *p = alpha << 24 | red << 16 | (u32)s << 8 | blue;
        }
        REMEMBER(*p);
        p++;
        if (++x == w) {
            x = 0;
            y++;
            if (k_bits_done(b)) break;
        }
    }
    if (!top && k_bits_done(b)) { /* half a picture is better than none; half a description is not */
        k_free(out);
        out = NULL;
    }
done:
    k_free(cache);
    k_free(meta);
    return out;
}

/* ---- transforms ------------------------------------------------------------------- */

static u32 add(u32 a, u32 b) {
    return (((a & 0xFF00FF00u) + (b & 0xFF00FF00u)) & 0xFF00FF00u) | (((a & 0xFF00FFu) + (b & 0xFF00FFu)) & 0xFF00FFu);
}

static u32 mean(u32 a, u32 b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }

static u32 clamped(u32 a, u32 b, u32 c, int half) { /* a + b - c, or a + (a - c) / 2 */
    u32 r = 0;
    for (int s = 0; s < 32; s += 8) {
        int p = (int)(a >> s & 255), q = (int)(b >> s & 255), t = (int)(c >> s & 255);
        int v = half ? p + (p - t) / 2 : p + q - t;
        r |= (u32)K_CLAMP(v, 0, 255) << s;
    }
    return r;
}

static u32 nearest(u32 l, u32 t, u32 tl) {
    int dl = 0, dt = 0;
    for (int s = 0; s < 32; s += 8) {
        dl += abs((int)(t >> s & 255) - (int)(tl >> s & 255));
        dt += abs((int)(l >> s & 255) - (int)(tl >> s & 255));
    }
    return dl < dt ? l : t;
}

static u32 guess(int mode, u32 l, const u32 *up) {
    u32 t = up[0], tl = up[-1], tr = up[1];
    switch (mode) {
    case 1: return l;
    case 2: return t;
    case 3: return tr;
    case 4: return tl;
    case 5: return mean(mean(l, tr), t);
    case 6: return mean(l, tl);
    case 7: return mean(l, t);
    case 8: return mean(tl, t);
    case 9: return mean(t, tr);
    case 10: return mean(mean(l, tl), mean(t, tr));
    case 11: return nearest(l, t, tl);
    case 12: return clamped(l, t, tl, 0);
    case 13: return clamped(mean(l, t), 0, tl, 1);
    default: return 0xFF000000u;
    }
}

static void predict(const Transform *t, u32 *p, int h) {
    int w = t->w, tw = blocks(w, t->bits), mask = (1 << t->bits) - 1;
    p[0] = add(p[0], 0xFF000000u);
    for (int x = 1; x < w; x++) p[x] = add(p[x], p[x - 1]);
    for (int y = 1; y < h; y++) {
        const u32 *modes = t->data + (y >> t->bits) * tw;
        p += w;
        p[0] = add(p[0], p[-w]);
        for (int x = 1, mode = 0; x < w; x++) { /* past the right edge comes the start of this row */
            if (x == 1 || !(x & mask)) mode = (int)(modes[x >> t->bits] >> 8 & 15);
            p[x] = add(p[x], guess(mode, p[x - 1], p + x - w));
        }
    }
}

static u32 shifted(u32 a, u32 b) { return (u32)((int8_t)(a & 255) * (int8_t)(b & 255) >> 5); }

static void cross_color(const Transform *t, u32 *p, int h) {
    int tw = blocks(t->w, t->bits);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < t->w; x++, p++) {
            u32 k = t->data[(y >> t->bits) * tw + (x >> t->bits)], c = *p, g = c >> 8;
            u32 r = (c >> 16) + shifted(k, g), b = c + shifted(k >> 8, g) + shifted(k >> 16, r);
            *p = (c & 0xFF00FF00u) | (r & 255) << 16 | (b & 255);
        }
    }
}

/* Several indices share a pixel when there are few colours. */
static u32 *palette(const Transform *t, const u32 *p, int h) {
    u32 *out = k_try_alloc((size_t)t->w * (size_t)h * sizeof(u32)), *o = out;
    int pw = blocks(t->w, t->bits), size = 8 >> t->bits;
    for (int y = 0; y < h && out; y++, p += pw) {
        for (int x = 0; x < t->w; x++) {
            u32 v = p[x >> t->bits] >> 8 & 255;
            int i = (int)(v >> (x & ((1 << t->bits) - 1)) * size) & ((1 << size) - 1);
            *o++ = i < t->colors ? t->data[i] : 0;
        }
    }
    return out;
}

static int read_transform(Lossless *z, Transform *t, int *w, int h) {
    t->w = *w;
    if (t->type == PALETTE) {
        t->colors = (int)k_bits_take(&z->b, 8) + 1;
        t->bits = t->colors > 16 ? 0 : t->colors > 4 ? 1 : t->colors > 2 ? 2 : 3;
        t->data = read_pixels(z, t->colors, 1, 0);
        for (int i = 1; i < t->colors && t->data; i++) t->data[i] = add(t->data[i], t->data[i - 1]);
        *w = blocks(*w, t->bits);
    } else if (t->type != SUBTRACT_GREEN) {
        t->bits = (int)k_bits_take(&z->b, 3) + 2;
        t->data = read_pixels(z, blocks(*w, t->bits), blocks(h, t->bits), 0);
    }
    return t->type == SUBTRACT_GREEN || t->data;
}

int k_vp8l_size(const u8 *d, size_t n, int *w, int *h) {
    if (n < 5 || d[0] != 0x2F || d[4] >> 5) return 0;
    u32 v = k_le32(d + 1); /* bit 28 tells whether there is alpha, but only as a hint */
    *w = (int)(v & 0x3FFF) + 1;
    *h = (int)(v >> 14 & 0x3FFF) + 1;
    return 1;
}

u32 *k_vp8l_decode(const u8 *d, size_t n, int bare, int *w, int *h) {
    Lossless z;
    Transform t[4];
    int nt = 0, seen = 0, ok = 1;
    u32 *p = NULL;
    memset(&z, 0, sizeof(z));
    memset(t, 0, sizeof(t));
    if (!bare && !k_vp8l_size(d, n, w, h)) return NULL;
    z.b.p = bare ? d : d + 5;
    z.b.end = d + n;
    int width = *w;
    while (ok && k_bits_take(&z.b, 1)) {
        int type = (int)k_bits_take(&z.b, 2);
        ok = !(seen >> type & 1); /* so there are at most four */
        seen |= 1 << type;
        if (ok) t[nt].type = type, ok = read_transform(&z, &t[nt++], &width, *h);
    }
    if (ok) p = read_pixels(&z, width, *h, 1);
    while (p && nt--) {
        if (t[nt].type == PREDICT) {
            predict(&t[nt], p, *h);
        } else if (t[nt].type == CROSS_COLOR) {
            cross_color(&t[nt], p, *h);
        } else if (t[nt].type == PALETTE) {
            u32 *q = palette(&t[nt], p, *h);
            k_free(p);
            p = q;
        } else {
            size_t count = (size_t)t[nt].w * (size_t)*h;
            for (size_t i = 0; i < count; i++) {
                u32 g = p[i] >> 8 & 255;
                p[i] = (p[i] & 0xFF00FF00u) | (((p[i] & 0xFF00FFu) + (g << 16 | g)) & 0xFF00FFu);
            }
        }
    }
    for (int i = 0; i < 4; i++) k_free(t[i].data);
    k_arena_free(&z.mem);
    return p;
}
