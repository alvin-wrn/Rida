#ifndef KIT_CODECS_H
#define KIT_CODECS_H

#include "kit/draw.h"
#include "kit/io.h"

KImage *k_png_decode(const u8 *d, size_t n);
KImage *k_gif_decode(const u8 *d, size_t n);
KImage *k_bmp_decode(const u8 *d, size_t n);

typedef struct KImageCodec {
    KImage *(*decode)(const u8 *d, size_t n);
    int (*probe)(const u8 *d, size_t n, int *w, int *h);
} KImageCodec;
extern const KImageCodec *k_webp; /* NULL until k_image_use_webp */

#endif
