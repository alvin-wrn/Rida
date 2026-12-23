/* PNG: every colour type and depth, tRNS and Adam7. Checksums are not verified:
 * a slightly damaged picture is worth more than none. */
#include "codecs.h"

#include <stdlib.h>

typedef struct Png {
    int w, h, depth, type, channels;
    u8 pal[256][4];
    int npal, has_key;
    u16 key[3];
} Png;

static void unfilter(u8 *row, const u8 *up, size_t n, size_t bpp, int filter) {
    size_t i;
    switch (filter) {
    case 1:
        for (i = bpp; i < n; i++) row[i] = (u8)(row[i] + row[i - bpp]);
        break;
    case 2:
        for (i = 0; i < n; i++) row[i] = (u8)(row[i] + up[i]);
        break;
    case 3:
        for (i = 0; i < n; i++) row[i] = (u8)(row[i] + ((i >= bpp ? row[i - bpp] : 0) + up[i]) / 2);
        break;
    case 4:
        for (i = 0; i < n; i++) {
            int a = i >= bpp ? row[i - bpp] : 0, b = up[i], c = i >= bpp ? up[i - bpp] : 0;
            int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
            row[i] = (u8)(row[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
        }
        break;
    }
}

static u32 pixel(const Png *p, const u8 *row, int x) {
    u32 s[4], max = p->depth == 16 ? 65535 : (1u << p->depth) - 1;
    for (int c = 0; c < p->channels; c++) {
        size_t i = (size_t)x * (size_t)p->channels + (size_t)c;
        if (p->depth == 8) s[c] = row[i];
        else if (p->depth == 16) s[c] = k_be16(row + i * 2);
        else s[c] = (u32)row[i * (size_t)p->depth / 8] >> (8 - p->depth - (int)(i * (size_t)p->depth % 8)) & max;
    }
    if (p->type == 3) {
        const u8 *q = p->pal[s[0] & 255];
        return k_premul((u32)q[3] << 24 | (u32)q[0] << 16 | (u32)q[1] << 8 | q[2]);
    }
    u32 a = 255;
    if (p->has_key) {
        int hit = 1;
        for (int c = 0; c < p->channels && c < 3; c++) hit &= s[c] == p->key[c];
        if (hit) a = 0;
    }
    for (int c = 0; c < p->channels; c++) s[c] = p->depth == 16 ? s[c] >> 8 : s[c] * 255 / max;
    if (p->type & 4) a = s[p->channels - 1];
    if (p->channels < 3) return k_premul(a << 24 | s[0] << 16 | s[0] << 8 | s[0]);
    return k_premul(a << 24 | s[0] << 16 | s[1] << 8 | s[2]);
}

KImage *k_png_decode(const u8 *d, size_t n) {
    Png p;
    KBuf z = {0}, raw = {0};
    KImage *im = NULL;
    int interlace = 0;
    memset(&p, 0, sizeof(p));
    memset(p.pal, 255, sizeof(p.pal));
    for (size_t i = 8; i + 12 <= n;) {
        size_t len = k_be32(d + i), left = n - i - 8;
        const u8 *t = d + i + 4, *c = d + i + 8;
        if (len > left) len = left;
        if (!memcmp(t, "IHDR", 4) && len >= 13) {
            static const u8 channels[7] = {1, 0, 3, 1, 2, 0, 4};
            p.w = (int)k_be32(c);
            p.h = (int)k_be32(c + 4);
            p.depth = c[8];
            p.type = c[9];
            interlace = c[12];
            p.channels = p.type < 7 ? channels[p.type] : 0;
        } else if (!memcmp(t, "PLTE", 4)) {
            p.npal = (int)K_MIN(len / 3, 256u);
            for (int k = 0; k < p.npal; k++) memcpy(p.pal[k], c + k * 3, 3);
        } else if (!memcmp(t, "tRNS", 4)) {
            if (p.type == 3) {
                for (size_t k = 0; k < len && k < 256; k++) p.pal[k][3] = c[k];
            } else if (len >= (size_t)(p.type == 0 ? 2 : 6)) {
                p.has_key = 1;
                for (int k = 0; k < (p.type == 0 ? 1 : 3); k++) p.key[k] = k_be16(c + k * 2);
            }
        } else if (!memcmp(t, "IDAT", 4)) {
            k_buf_append(&z, c, len);
        } else if (!memcmp(t, "IEND", 4)) {
            break;
        }
        i += len + 12;
    }
    int depth_ok = p.depth == 8 || (p.depth == 16 && p.type != 3) ||
                   ((p.depth == 1 || p.depth == 2 || p.depth == 4) && (p.type == 0 || p.type == 3));
    if (!p.channels || !depth_ok || !(im = k_image_new(p.w, p.h))) goto done;
    size_t bits = (size_t)(p.channels * p.depth), bpp = K_MAX(bits / 8, 1u);
    k_zlib_inflate(z.data, z.len, &raw, ((size_t)p.w * bits / 8 + 16) * (size_t)p.h * 2 + 4096);
    static const u8 ox[7] = {0, 4, 0, 2, 0, 1, 0}, oy[7] = {0, 0, 4, 0, 2, 0, 1};
    static const u8 sx[7] = {8, 8, 4, 4, 2, 2, 1}, sy[7] = {8, 8, 8, 4, 4, 2, 2};
    size_t at = 0;
    im->opaque = !(p.type & 4) && !p.has_key;
    for (int k = 0; p.type == 3 && k < 256; k++) im->opaque &= p.pal[k][3] == 255;
    for (int pass = interlace ? 0 : 6; pass < 7; pass++) {
        int x0 = interlace ? ox[pass] : 0, y0 = interlace ? oy[pass] : 0;
        int dx = interlace ? sx[pass] : 1, dy = interlace ? sy[pass] : 1;
        if (p.w <= x0 || p.h <= y0) continue;
        int pw = (p.w - x0 + dx - 1) / dx, ph = (p.h - y0 + dy - 1) / dy;
        size_t stride = ((size_t)pw * bits + 7) / 8;
        u8 *zero = k_alloc(stride);
        const u8 *up = zero;
        for (int y = 0; y < ph && at + 1 + stride <= raw.len; y++) {
            u8 *row = raw.data + at + 1;
            unfilter(row, up, stride, bpp, raw.data[at]);
            u32 *out = im->px + (size_t)(y0 + y * dy) * (size_t)p.w;
            if (p.type == 2 && p.depth == 8 && !p.has_key) {
                const u8 *s = row;
                for (int x = x0; x < p.w; x += dx, s += 3) out[x] = 0xFF000000u | (u32)s[0] << 16 | (u32)s[1] << 8 | s[2];
            } else {
                for (int x = 0; x < pw; x++) out[x0 + x * dx] = pixel(&p, row, x);
            }
            up = row;
            at += 1 + stride;
        }
        k_free(zero);
    }
done:
    k_buf_free(&z);
    k_buf_free(&raw);
    return im;
}
