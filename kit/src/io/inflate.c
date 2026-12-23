/* DEFLATE (RFC 1951) and zlib (RFC 1950) decompression. */
#include "kit/io.h"

#define FAST_BITS 10

typedef struct Huff {
    u16 fast[1 << FAST_BITS]; /* symbol << 4 | length; 0 = longer code */
    u16 count[16], symbol[288];
} Huff;

typedef struct Bits {
    const u8 *p, *end;
    u64 acc;
    int n;
    int overrun; /* bits invented past the end of the input */
} Bits;

static void refill(Bits *b) {
    while (b->n <= 56) {
        if (b->p < b->end) {
            b->acc |= (u64)*b->p++ << b->n;
        } else {
            b->overrun += 8;
        }
        b->n += 8;
    }
}

static u32 take(Bits *b, int n) {
    if (b->n < n) refill(b);
    u32 v = (u32)(b->acc & (((u64)1 << n) - 1));
    b->acc >>= n;
    b->n -= n;
    return v;
}

static int exhausted(const Bits *b) { return b->overrun > b->n; }

static int build(Huff *h, const u8 *len, int n) {
    int offs[16], code = 0, next[16];
    memset(h, 0, sizeof(*h));
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->count[i];
    int left = 1;
    for (int i = 1; i < 16; i++) {
        left = left * 2 - h->count[i];
        if (left < 0) return 0;
        code = (code + h->count[i - 1]) << 1;
        next[i] = code;
    }
    for (int i = 0; i < n; i++) {
        int l = len[i];
        if (!l) continue;
        h->symbol[offs[l]++] = (u16)i;
        int c = next[l]++;
        if (l > FAST_BITS) continue;
        int rev = 0;
        for (int k = 0; k < l; k++) rev |= (c >> k & 1) << (l - 1 - k);
        for (; rev < 1 << FAST_BITS; rev += 1 << l) h->fast[rev] = (u16)(i << 4 | l);
    }
    return 1;
}

static int decode(Bits *b, const Huff *h) {
    if (b->n < 16) refill(b);
    u32 e = h->fast[b->acc & ((1 << FAST_BITS) - 1)];
    if (e) {
        b->acc >>= e & 15;
        b->n -= (int)(e & 15);
        return (int)(e >> 4);
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)(b->acc >> (l - 1) & 1);
        int count = h->count[l];
        if (code - count < first) {
            b->acc >>= l;
            b->n -= l;
            return h->symbol[index + code - first];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static const u16 len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const u8 len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const u16 dist_base[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                  193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const u8 dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                  6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

typedef struct Tables { Huff lit, dist; } Tables;

static int read_tables(Bits *b, Tables *t, int fixed) {
    u8 len[320];
    if (fixed) {
        int i = 0;
        for (; i < 144; i++) len[i] = 8;
        for (; i < 256; i++) len[i] = 9;
        for (; i < 280; i++) len[i] = 7;
        for (; i < 288; i++) len[i] = 8;
        build(&t->lit, len, 288);
        memset(len, 5, 30);
        return build(&t->dist, len, 30);
    }
    static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int nlit = (int)take(b, 5) + 257, ndist = (int)take(b, 5) + 1, nlen = (int)take(b, 4) + 4;
    if (nlit > 286) return 0;
    memset(len, 0, 19);
    for (int i = 0; i < nlen; i++) len[order[i]] = (u8)take(b, 3);
    if (!build(&t->lit, len, 19)) return 0;
    int i = 0;
    while (i < nlit + ndist) {
        int s = decode(b, &t->lit);
        if (s < 0 || exhausted(b)) return 0;
        if (s < 16) {
            len[i++] = (u8)s;
            continue;
        }
        int v = 0, rep;
        if (s == 16) {
            if (!i) return 0;
            v = len[i - 1];
            rep = 3 + (int)take(b, 2);
        } else {
            rep = s == 17 ? 3 + (int)take(b, 3) : 11 + (int)take(b, 7);
        }
        if (i + rep > nlit + ndist) return 0;
        while (rep--) len[i++] = (u8)v;
    }
    return build(&t->lit, len, nlit) && build(&t->dist, len + nlit, ndist);
}

int k_inflate(const u8 *src, size_t n, KBuf *out, size_t limit) {
    Bits b = {src, src + n, 0, 0, 0};
    Tables *t = k_alloc(sizeof(*t));
    size_t start = out->len;
    int last = 0, ok = 1;
    if (!limit) limit = (size_t)1 << 31;
    while (!last && ok) {
        last = (int)take(&b, 1);
        int type = (int)take(&b, 2);
        if (exhausted(&b)) {
            ok = 0;
        } else if (type == 0) {
            take(&b, b.n & 7);
            u32 len = take(&b, 16), nlen = take(&b, 16);
            if ((len ^ 0xFFFF) != nlen || exhausted(&b)) {
                ok = 0;
                break;
            }
            /* whole bytes already pulled into the accumulator come first */
            while (len && b.n >= 8 && !exhausted(&b)) {
                k_buf_byte(out, (u8)take(&b, 8));
                len--;
            }
            size_t left = (size_t)(b.end - b.p), copy = K_MIN((size_t)len, left);
            if (len) {
                k_buf_append(out, b.p, copy);
                b.p += copy;
                ok = copy == len;
            }
        } else if (type == 3) {
            ok = 0;
        } else {
            ok = read_tables(&b, t, type == 1);
            while (ok) {
                int s = decode(&b, &t->lit);
                if (s < 256) {
                    if (s < 0 || exhausted(&b)) {
                        ok = 0;
                        break;
                    }
                    k_buf_byte(out, (u8)s);
                    continue;
                }
                if (s == 256) break;
                s -= 257;
                if (s >= 29) {
                    ok = 0;
                    break;
                }
                size_t len = len_base[s] + take(&b, len_extra[s]);
                int d = decode(&b, &t->dist);
                if (d < 0 || d >= 30) {
                    ok = 0;
                    break;
                }
                size_t dist = dist_base[d] + take(&b, dist_extra[d]);
                if (dist > out->len - start || exhausted(&b)) {
                    ok = 0;
                    break;
                }
                k_buf_reserve(out, len);
                u8 *q = out->data + out->len;
                const u8 *r = q - dist;
                out->len += len;
                while (len--) *q++ = *r++;
                if (out->len - start > limit) {
                    ok = 0;
                    break;
                }
            }
        }
        if (out->len - start > limit) ok = 0;
    }
    k_free(t);
    return ok;
}

int k_zlib_inflate(const u8 *src, size_t n, KBuf *out, size_t limit) {
    if (n >= 2 && (src[0] & 15) == 8 && (src[0] << 8 | src[1]) % 31 == 0) {
        size_t skip = src[1] & 0x20 ? 6 : 2;
        if (n > skip) return k_inflate(src + skip, n - skip, out, limit);
    }
    return k_inflate(src, n, out, limit); /* some writers omit the header */
}
