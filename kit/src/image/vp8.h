/* The two formats a WebP picture may have inside. */
#ifndef KIT_VP8_H
#define KIT_VP8_H

#include "codecs.h"

/* Lossless. Straight 0xAARRGGBB, to release with k_free; NULL if damaged.
 * With `bare` there is no header and the size is given: alpha channels. */
u32 *k_vp8l_decode(const u8 *d, size_t n, int bare, int *w, int *h);
int k_vp8l_size(const u8 *d, size_t n, int *w, int *h);

/* Lossy: a key frame. The planes have room around them; each points at its
 * first pixel. Chroma has half the size, rounded up. */
typedef struct KVp8Frame {
    int w, h, mbw, mbh; /* in pixels, and in macroblocks */
    int stride[3];
    u8 *plane[3];
    u8 *mem;
} KVp8Frame;
int k_vp8_decode(KVp8Frame *f, const u8 *d, size_t n); /* 0 = nothing usable; release `mem` */
int k_vp8_size(const u8 *d, size_t n, int *w, int *h);

/* ---- parts of the lossy decoder ---- */

/* vp8_predict.c. `left` and `above` say whether there is a macroblock there. */
enum { K_VP8_DC, K_VP8_V, K_VP8_H, K_VP8_TM };
void k_vp8_predict(u8 *p, int stride, int size, int mode, int left, int above);
void k_vp8_predict4(u8 *p, int stride, int mode, const u8 *above_right);
void k_vp8_idct(const int16_t *c, u8 *p, int stride); /* adds */
void k_vp8_iwht(const int16_t *in, int16_t *out);     /* to the first of every 16 */

/* vp8_filter.c. What to do in one macroblock; level 0 is nothing. */
typedef struct KVp8Filter {
    u8 level, inner_limit, hev, inside; /* `inside`: also between its blocks */
} KVp8Filter;
void k_vp8_filter(const KVp8Frame *f, const KVp8Filter *mb, int simple);

/* vp8_tables.c */
extern const u8 k_vp8_dc[128];
extern const u16 k_vp8_ac[128];
extern const u8 k_vp8_block_modes[10 * 10 * 9], k_vp8_coef[4 * 8 * 3 * 11], k_vp8_coef_update[4 * 8 * 3 * 11];

#endif
