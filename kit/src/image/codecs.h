#ifndef KIT_CODECS_H
#define KIT_CODECS_H

#include "kit/draw.h"
#include "kit/io.h"

KImage *k_png_decode(const u8 *d, size_t n);
KImage *k_gif_decode(const u8 *d, size_t n);
KImage *k_bmp_decode(const u8 *d, size_t n);

#endif
