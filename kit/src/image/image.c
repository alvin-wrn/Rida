#include "codecs.h"

const KImageCodec *k_webp;

KImage *k_image_new(int w, int h) {
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || (u64)w * (u64)h > 400000000u) return NULL;
    KImage *im = k_alloc(sizeof(*im));
    im->px = k_try_alloc((size_t)w * (size_t)h * sizeof(u32));
    if (!im->px) {
        k_free(im);
        return NULL;
    }
    im->w = w;
    im->h = h;
    return im;
}

void k_image_free(KImage *im) {
    while (im) {
        KImage *next = im->half;
        k_free(im->px);
        k_free(im);
        im = next;
    }
}

static int is_png(const u8 *d, size_t n) { return n > 24 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8); }
static int is_jpeg(const u8 *d, size_t n) { return n > 4 && d[0] == 0xFF && d[1] == 0xD8; }
static int is_gif(const u8 *d, size_t n) { return n > 13 && !memcmp(d, "GIF8", 4); }
static int is_bmp(const u8 *d, size_t n) { return n > 54 && d[0] == 'B' && d[1] == 'M'; }

static int is_webp(const u8 *d, size_t n) { return k_webp && n > 20 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4); }

static KImage *from_jpeg(const u8 *d, size_t n) {
    int w, h, comps;
    u8 *raw = k_jpeg_decode(d, n, -1, &w, &h, &comps);
    if (!raw) return NULL;
    KImage *im = k_image_new(w, h);
    if (im) {
        size_t count = (size_t)w * (size_t)h;
        im->opaque = 1;
        const u8 *s = raw;
        for (size_t i = 0; i < count; i++, s += comps) {
            u32 r, g, b;
            if (comps == 1) {
                r = g = b = s[0];
            } else if (comps == 3) {
                r = s[0], g = s[1], b = s[2];
            } else {
                u32 k = 255u - s[3];
                r = (255u - s[0]) * k / 255, g = (255u - s[1]) * k / 255, b = (255u - s[2]) * k / 255;
            }
            im->px[i] = 0xFF000000u | r << 16 | g << 8 | b;
        }
    }
    k_free(raw);
    return im;
}

KImage *k_image_decode(const u8 *d, size_t n) {
    if (is_png(d, n)) return k_png_decode(d, n);
    if (is_jpeg(d, n)) return from_jpeg(d, n);
    if (is_gif(d, n)) return k_gif_decode(d, n);
    if (is_bmp(d, n)) return k_bmp_decode(d, n);
    if (is_webp(d, n)) return k_webp->decode(d, n);
    return NULL;
}

int k_image_probe(const u8 *d, size_t n, int *w, int *h) {
    if (is_png(d, n)) {
        *w = (int)k_be32(d + 16);
        *h = (int)k_be32(d + 20);
    } else if (is_gif(d, n)) {
        *w = k_le16(d + 6);
        *h = k_le16(d + 8);
    } else if (is_bmp(d, n)) {
        *w = (int)k_le32(d + 18);
        *h = (int)k_le32(d + 22);
        if (*h < 0) *h = -*h;
    } else if (is_webp(d, n)) {
        if (!k_webp->probe(d, n, w, h)) return 0;
    } else if (is_jpeg(d, n)) {
        size_t i = 2;
        for (;;) {
            while (i < n && d[i] != 0xFF) i++;
            while (i < n && d[i] == 0xFF) i++;
            if (i + 8 >= n) return 0;
            u8 m = d[i++];
            if (m == 0xD9 || m == 0xDA) return 0;
            if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) continue;
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                *h = k_be16(d + i + 3);
                *w = k_be16(d + i + 5);
                break;
            }
            i += k_be16(d + i);
        }
    } else {
        return 0;
    }
    return *w > 0 && *h > 0;
}
