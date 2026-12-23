/* BZZ: a Burrows-Wheeler compressor over the ZP coder, used for directories,
 * text and annotations. */
#include "djvu.h"
#include "zp.h"

#define BLOCK_MAX (4096 * 1024)

/* `n` bits, most significant first, each with a model chosen by the previous. */
static int tree_bits(Zp *z, ZpCtx *ctx, int n) {
    int v = 1;
    while (v < 1 << n) v = v << 1 | zp_decode(z, &ctx[v - 1]);
    return v - (1 << n);
}

/* Rank in the move-to-front list; 256 is the end-of-block marker. */
static int read_rank(Zp *z, ZpCtx *ctx, int previous) {
    int c = K_MIN(previous, 2);
    if (zp_decode(z, &ctx[c])) return 0;
    if (zp_decode(z, &ctx[3 + c])) return 1;
    ctx += 6;
    for (int n = 1; n < 8; n++) {
        if (zp_decode(z, ctx)) return (1 << n) + tree_bits(z, ctx + 1, n);
        ctx += 1 << n;
    }
    return 256;
}

/* Returns bytes appended, 0 at the end, -1 on damage. */
static int decode_block(Zp *z, ZpCtx *ctx, KBuf *out) {
    int size = 0;
    for (int i = 0; i < 24; i++) size = size << 1 | zp_bit(z);
    if (!size) return 0;
    if (size > BLOCK_MAX || zp_eof(z)) return -1;
    int shift = 0;
    if (zp_bit(z)) shift = 1 + zp_bit(z);

    u32 *link = k_try_alloc((size_t)size * sizeof(u32)); /* symbol << 24 | how many before */
    if (!link) return -1;
    u8 order[256];
    u32 freq[4] = {0}, add = 4, count[256] = {0};
    int rank = 3, marker = -1;
    for (int i = 0; i < 256; i++) order[i] = (u8)i;
    for (int i = 0; i < size; i++) {
        if (zp_eof(z)) goto damaged;
        rank = read_rank(z, ctx, rank);
        if (rank == 256) {
            marker = i;
            continue;
        }
        u8 c = order[rank];
        link[i] = (u32)c << 24 | count[c]++;
        /* Move to front, held back by how often the leaders were seen. */
        add += add >> shift;
        if (add > 0x10000000) {
            add >>= 24;
            for (int k = 0; k < 4; k++) freq[k] >>= 24;
        }
        u32 f = add + (rank < 4 ? freq[rank] : 0);
        int k = rank;
        for (; k >= 4; k--) order[k] = order[k - 1];
        for (; k > 0 && f >= freq[k - 1]; k--) order[k] = order[k - 1], freq[k] = freq[k - 1];
        order[k] = c;
        freq[k] = f;
    }
    if (marker < 1) goto damaged;

    u32 start[256], total = 1;
    for (int i = 0; i < 256; i++) start[i] = total, total += count[i];
    size_t base = out->len;
    k_buf_reserve(out, (size_t)size);
    int at = 0;
    for (int left = size - 1; left > 0;) {
        if (at == marker || at >= size) { /* the chain must end at the marker, after everything */
            out->len = base;
            goto damaged;
        }
        u8 c = (u8)(link[at] >> 24);
        out->data[base + (size_t)--left] = c;
        at = (int)(start[c] + (link[at] & 0xFFFFFF));
    }
    out->len = base + (size_t)size - 1;
    k_free(link);
    return size - 1;
damaged:
    k_free(link);
    return -1;
}

int bzz_decode(const u8 *d, size_t n, KBuf *out, size_t limit) {
    Zp z;
    ZpCtx ctx[300] = {0};
    int got;
    zp_init(&z, d, n);
    while ((got = decode_block(&z, ctx, out)) > 0)
        if (out->len > limit) return 0;
    return got == 0;
}
