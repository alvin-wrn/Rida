/*
 * Image decoders shared by the format plugins. Every input is untrusted: damage
 * never crashes, and a picture that breaks half way through is returned with
 * what could be decoded. NULL means nothing usable. Free results with k_free.
 */
#ifndef CODECS_H
#define CODECS_H

#include "kit/base.h"

/* CCITT Group 3 and 4 fax, with the parameters of PDF's CCITTFaxDecode:
 * k < 0 Group 4, 0 Group 3 1-D, > 0 Group 3 mixed. The result is packed 1 bpp,
 * rows padded to bytes, 1 = white unless `black_is_1`. `rows` 0 = unknown;
 * `out_rows` receives how many rows the result has. */
u8 *codec_ccitt_decode(const u8 *d, size_t n, int k, int columns, int rows, int black_is_1, int byte_align,
                       int end_of_line, int *out_rows);

/* JBIG2 in the PDF-embedded organisation: segments without a file header.
 * `globals` may be NULL. The result is w x h, packed 1 bpp, 1 = black. */
u8 *codec_jbig2_decode(const u8 *d, size_t n, const u8 *globals, size_t nglobals, int w, int h);

/* JPEG 2000, as a JP2 file or a raw codestream. The result is interleaved
 * 8-bit samples. `colorspace`: 0 unknown, 1 gray, 2 RGB, 3 CMYK; sYCC is
 * converted to RGB. With `has_alpha` the last component is the opacity. */
u8 *codec_jpx_decode(const u8 *d, size_t n, int *w, int *h, int *comps, int *has_alpha, int *colorspace);

#endif