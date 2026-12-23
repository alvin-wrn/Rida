/* BMP: uncompressed 1, 4, 8, 24 and 32 bits. */
#include "codecs.h"

KImage *k_bmp_decode(const u8 *d, size_t n) {
    size_t at = k_le32(d + 10), head = k_le32(d + 14);
    int w = (int)k_le32(d + 18), h = (int)k_le32(d + 22), bpp = k_le16(d + 28), comp = (int)k_le32(d + 30);
    int down = h < 0;
    if (down) h = -h;
    if ((comp != 0 && comp != 3) || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) return NULL;
    KImage *im = k_image_new(w, h);
    if (!im) return NULL;
    im->opaque = 1;
    const u8 *pal = d + 14 + head;
    size_t npal = bpp <= 8 ? (size_t)1 << bpp : 0, stride = ((size_t)w * (size_t)bpp + 31) / 32 * 4;
    if (head > n || 14 + head + npal * 4 > n) return im;
    for (int y = 0; y < h; y++) {
        size_t off = at + stride * (size_t)(down ? y : h - 1 - y);
        if (off > n || n - off < stride) continue;
        const u8 *s = d + off;
        u32 *o = im->px + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            const u8 *q;
            if (bpp >= 24) q = s + x * (bpp / 8);
            else q = pal + (size_t)(s[x * bpp / 8] >> (8 - bpp - x * bpp % 8) & ((1 << bpp) - 1)) * 4;
            o[x] = 0xFF000000u | (u32)q[2] << 16 | (u32)q[1] << 8 | q[0];
        }
    }
    return im;
}
