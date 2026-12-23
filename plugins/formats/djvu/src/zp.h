/*
 * ZP coder: the adaptive binary arithmetic decoder under every DjVu codec.
 * It is inline because JB2 and IW44 spend most of their time in it.
 */
#ifndef DJVU_ZP_H
#define DJVU_ZP_H

#include "kit/base.h"

typedef struct ZpState { u16 p, m; u8 up, down; } ZpState;
extern const ZpState zp_states[256];

typedef u8 ZpCtx; /* index into zp_states; its low bit is the likely symbol */

typedef struct Zp {
    u32 a, code, fence, buffer;
    int bits;
    const u8 *p, *end;
    int over; /* bytes invented after the end of the data */
} Zp;

static inline void zp_fill(Zp *z) {
    while (z->bits <= 24) {
        u32 b = 0xFF;
        if (z->p < z->end) b = *z->p++;
        else if (z->over < 1000) z->over++;
        z->buffer = z->buffer << 8 | b;
        z->bits += 8;
    }
}

/* The encoder may drop trailing bytes, so reading a few past the end is normal;
 * many means the data was cut and what follows is noise. */
static inline int zp_eof(const Zp *z) { return z->over > 40; }

static inline void zp_init(Zp *z, const u8 *d, size_t n) {
    memset(z, 0, sizeof(*z));
    z->p = d, z->end = d + n;
    zp_fill(z);
    z->bits -= 16;
    z->code = z->buffer >> z->bits & 0xFFFF;
    zp_fill(z);
    z->fence = K_MIN(z->code, 0x7FFFu);
}

static inline void zp_shift(Zp *z, u32 a, int n) {
    z->bits -= n;
    z->a = a << n & 0xFFFF;
    z->code = (z->code << n & 0xFFFF) | (z->buffer >> z->bits & ((1u << n) - 1));
    if (z->bits < 16) zp_fill(z);
    z->fence = K_MIN(z->code, 0x7FFFu);
}

/* Takes the unlikely branch: rescales by the leading ones of the interval. */
static inline void zp_lps(Zp *z, u32 split) {
    split = 0x10000 - split;
    u32 a = (z->a + split) & 0xFFFF;
    z->code = (z->code + split) & 0xFFFF;
    int n = __builtin_clz(~(a << 16));
    zp_shift(z, a, K_MIN(n, 16));
}

static inline int zp_decode(Zp *z, ZpCtx *ctx) {
    const ZpState *s = &zp_states[*ctx];
    int bit = *ctx & 1;
    u32 split = z->a + s->p;
    if (split <= z->fence) {
        z->a = split;
        return bit;
    }
    u32 d = 0x6000 + ((split + z->a) >> 2);
    if (split > d) split = d;
    if (split > z->code) {
        *ctx = s->down;
        zp_lps(z, split);
        return bit ^ 1;
    }
    if (z->a >= s->m) *ctx = s->up;
    zp_shift(z, split, 1);
    return bit;
}

static inline int zp_raw(Zp *z, u32 split) {
    if (split > z->code) {
        zp_lps(z, split);
        return 1;
    }
    zp_shift(z, split, 1);
    return 0;
}

/* Bits without a model: the plain variant, and the one IW44 uses for signs. */
static inline int zp_bit(Zp *z) { return zp_raw(z, 0x8000 + (z->a >> 1)); }
static inline int zp_iw_bit(Zp *z) { return zp_raw(z, 0x8000 + (z->a * 3 >> 3)); }

#endif
