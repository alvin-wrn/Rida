/* WebP: the container, the alpha channel of lossy pictures, and the first frame
 * of animations (RFC 9649, section 2). */
#include "vp8.h"

typedef struct Span {
    const u8 *p;
    size_t n;
} Span;

typedef struct Parts {
    Span lossy, lossless, alpha, frame;
    int w, h; /* of the canvas, or 0 */
} Parts;

static int le24(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16; }

static void find_parts(const u8 *d, size_t n, Parts *o) {
    while (n >= 8 && !o->lossy.p && !o->lossless.p && !o->frame.p) {
        Span s = {d + 8, K_MIN(k_le32(d + 4), n - 8)};
        if (!memcmp(d, "VP8 ", 4)) o->lossy = s;
        else if (!memcmp(d, "VP8L", 4)) o->lossless = s;
        else if (!memcmp(d, "ALPH", 4)) o->alpha = s;
        else if (!memcmp(d, "ANMF", 4) && s.n >= 16) o->frame = s;
        else if (!memcmp(d, "VP8X", 4) && s.n >= 10) o->w = le24(s.p + 4) + 1, o->h = le24(s.p + 7) + 1;
        size_t step = 8 + s.n + (s.n & 1);
        if (step >= n) return;
        d += step;
        n -= step;
    }
}

/* ---- alpha ------------------------------------------------------------------------ */

/* Fills the alpha of `im`, whose colours are there. What is missing is opaque. */
static void add_alpha(KImage *im, Span s) {
    if (s.n < 2) return;
    int w = im->w, h = im->h, packed = s.p[0] & 3, filter = s.p[0] >> 2 & 3;
    size_t count = (size_t)w * (size_t)h;
    const u8 *raw = s.p + 1;
    u32 *green = NULL;
    if (packed == 1) green = k_vp8l_decode(raw, s.n - 1, 1, &w, &h);
    if (packed > 1 || (packed && !green) || (!packed && s.n - 1 < count)) return;
    u8 *up = k_alloc((size_t)w + 1), *row = k_alloc((size_t)w + 1); /* from 1 on */
    u32 *p = im->px;
    int all = 255;
    for (int y = 0; y < h; y++) {
        for (int x = 1; x <= w; x++, p++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x - 1;
            int guess = 0, left = row[x - 1], above = up[x];
            if (filter && (x > 1 || y)) {
                if (!y) guess = left;
                else if (x == 1 || filter == 2) guess = above;
                else if (filter == 1) guess = left;
                else guess = left + above - up[x - 1], guess = K_CLAMP(guess, 0, 255);
            }
            row[x] = (u8)(guess + (int)(green ? green[i] >> 8 & 255 : raw[i]));
            all &= row[x];
            *p = k_premul((*p & 0xFFFFFFu) | (u32)row[x] << 24);
        }
        u8 *t = up;
        up = row;
        row = t;
    }
    im->opaque = all == 255;
    k_free(up);
    k_free(row);
    k_free(green);
}

/* ---- colour ----------------------------------------------------------------------- */

/* A row of chroma at twice the size, each sample weighing 9, 3, 3 and 1. */
static void widen(const u8 *near_row, const u8 *far_row, int w, u8 *out) {
    int last = (w + 1) / 2 - 1;
    for (int x = 0; x < w; x++) {
        int a = x >> 1, b = x & 1 ? K_MIN(a + 1, last) : K_MAX(a - 1, 0);
        out[x] = (u8)((9 * near_row[a] + 3 * near_row[b] + 3 * far_row[a] + far_row[b] + 8) >> 4);
    }
}

static u32 channel(int v) { return v < 0 ? 0 : v > 16383 ? 255 : (u32)v >> 6; }

static KImage *from_yuv(const KVp8Frame *f) {
    KImage *im = k_image_new(f->w, f->h);
    if (!im) return NULL;
    im->opaque = 1;
    u8 *uv = k_alloc((size_t)f->w * 2);
    int last = (f->h + 1) / 2 - 1;
    u32 *p = im->px;
    for (int y = 0; y < f->h; y++) {
        const u8 *luma = f->plane[0] + y * f->stride[0];
        int a = y >> 1, b = y & 1 ? K_MIN(a + 1, last) : K_MAX(a - 1, 0);
        for (int k = 0; k < 2; k++) widen(f->plane[k + 1] + a * f->stride[1], f->plane[k + 1] + b * f->stride[1], f->w, uv + k * f->w);
        for (int x = 0; x < f->w; x++) {
            int l = luma[x] * 19077 >> 8, u = uv[x], v = uv[f->w + x];
            u32 red = channel(l + (v * 26149 >> 8) - 14234);
            u32 green = channel(l - (u * 6419 >> 8) - (v * 13320 >> 8) + 8708);
            u32 blue = channel(l + (u * 33050 >> 8) - 17685);
            *p++ = 0xFF000000u | red << 16 | green << 8 | blue;
        }
    }
    k_free(uv);
    return im;
}

static KImage *from_argb(const u32 *s, int w, int h) {
    KImage *im = k_image_new(w, h);
    u32 all = 0xFF000000u;
    if (!im) return NULL;
    for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++) {
        all &= s[i];
        im->px[i] = k_premul(s[i]);
    }
    im->opaque = all == 0xFF000000u;
    return im;
}

/* ---- picture ------------------------------------------------------------------------ */

/* A few damaged bytes must not cost a gigabyte: past 16 megapixels, the size
 * has to be in some proportion to the data. */
static int plausible(int w, int h, size_t n) { return (u64)w * (u64)h <= ((u64)1 << 24) + ((u64)n << 16); }

static KImage *decode_parts(const Parts *o) {
    KImage *im = NULL;
    int w, h;
    if (o->lossless.p) {
        if (!k_vp8l_size(o->lossless.p, o->lossless.n, &w, &h) || !plausible(w, h, o->lossless.n)) return NULL;
        u32 *px = k_vp8l_decode(o->lossless.p, o->lossless.n, 0, &w, &h);
        if (px) im = from_argb(px, w, h);
        k_free(px);
    } else if (o->lossy.p) {
        KVp8Frame f;
        if (!k_vp8_size(o->lossy.p, o->lossy.n, &w, &h) || !plausible(w, h, o->lossy.n)) return NULL;
        if (k_vp8_decode(&f, o->lossy.p, o->lossy.n)) im = from_yuv(&f);
        k_free(f.mem);
        if (im && o->alpha.p) add_alpha(im, o->alpha);
    }
    return im;
}

static KImage *decode(const u8 *d, size_t n) {
    Parts o = {{0}, {0}, {0}, {0}, 0, 0};
    find_parts(d + 12, n - 12, &o);
    if (!o.frame.p) return decode_parts(&o);
    Parts first = {{0}, {0}, {0}, {0}, 0, 0};
    const u8 *a = o.frame.p;
    find_parts(a + 16, o.frame.n - 16, &first);
    KImage *im = decode_parts(&first);
    int x0 = le24(a) * 2, y0 = le24(a + 3) * 2;
    if (!im || !o.w || (!x0 && !y0 && im->w == o.w && im->h == o.h)) return im;
    KImage *all = plausible(o.w, o.h, n) ? k_image_new(o.w, o.h) : NULL;
    for (int y = 0; all && y < im->h && y0 + y < o.h && x0 < o.w; y++)
        memcpy(all->px + (size_t)(y0 + y) * (size_t)o.w + x0, im->px + (size_t)y * (size_t)im->w, (size_t)K_MIN(im->w, o.w - x0) * sizeof(u32));
    k_image_free(im);
    return all;
}

static int probe(const u8 *d, size_t n, int *w, int *h) {
    Parts o = {{0}, {0}, {0}, {0}, 0, 0};
    find_parts(d + 12, n - 12, &o);
    if (o.frame.p && o.w) return *w = o.w, *h = o.h, 1;
    if (o.frame.p) find_parts(o.frame.p + 16, o.frame.n - 16, &o);
    if (o.lossless.p) return k_vp8l_size(o.lossless.p, o.lossless.n, w, h);
    return o.lossy.p && k_vp8_size(o.lossy.p, o.lossy.n, w, h);
}

void k_image_use_webp(void) {
    static const KImageCodec codec = {decode, probe};
    k_webp = &codec;
}
