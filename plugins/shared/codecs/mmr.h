/* Internal to the codecs: the T.6 decoder as JBIG2 needs it. */
#ifndef CODECS_MMR_H
#define CODECS_MMR_H

#include "kit/base.h"

/* Decodes a Group 4 bitmap into `out` (zeroed, packed, 1 = black). Returns the
 * bytes used, the end-of-block marker included when there is one. */
size_t codec_mmr_region(const u8 *d, size_t n, int w, int h, u8 *out, size_t stride);

#endif