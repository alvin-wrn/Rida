/* Bits from the least significant one, and canonical prefix codes over them.
 * Shared by Brotli and lossless WebP. */
#ifndef KIT_LSBITS_H
#define KIT_LSBITS_H

#include "kit/base.h"

typedef struct KBits {
    const u8 *p, *end;
    u64 acc;
    int n;
    int overrun; /* bits invented past the end of the input */
} KBits;

static inline void k_bits_fill(KBits *b) {
    if (b->end - b->p >= 8) { /* as many whole bytes as fit */
        u64 v;
        memcpy(&v, b->p, 8);
        b->acc |= v << b->n;
        b->p += (63 - b->n) >> 3;
        b->n |= 56;
        return;
    }
    for (; b->n <= 56; b->n += 8) {
        if (b->p < b->end) b->acc |= (u64)*b->p++ << b->n;
        else b->overrun += 8;
    }
}

static inline u32 k_bits_take(KBits *b, int n) { /* up to 32 */
    if (b->n < n) k_bits_fill(b);
    u32 v = (u32)(b->acc & (((u64)1 << n) - 1));
    b->acc >>= n;
    b->n -= n;
    return v;
}

static inline int k_bits_done(const KBits *b) { return b->overrun > b->n; } /* read past the end */

#define K_CODE_BITS 8

typedef struct KCode {
    u16 *fast;       /* symbol << 4 | length; 0xFFFF = longer than `bits` */
    u16 *symbol;     /* in the order of their codes, when there are longer ones */
    u16 count[16];
    int bits;
} KCode;

/* From the length of the code of each symbol, at most 15, in the memory of the
 * arena. A single symbol takes no bits. Returns 0 if the code is not complete. */
int k_code_build(KCode *c, KArena *a, const u8 *len, int n);
void k_code_single(KCode *c, KArena *a, int symbol);

static inline int k_code_read(KBits *b, const KCode *c) {
    if (b->n < 16) k_bits_fill(b);
    u32 e = c->fast[b->acc & ((1u << c->bits) - 1)];
    if (e != 0xFFFF) {
        b->acc >>= e & 15;
        b->n -= (int)(e & 15);
        return (int)(e >> 4);
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)(b->acc >> (l - 1) & 1);
        int count = c->count[l];
        if (code - count < first) {
            b->acc >>= l;
            b->n -= l;
            return c->symbol[index + code - first];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return 0; /* not with a complete code */
}

#endif