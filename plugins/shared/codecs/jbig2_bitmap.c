#include "jbig2.h"

#define MEMORY_LIMIT ((size_t)768 << 20)

void *jb_alloc(Jb *j, size_t size) {
    if (size > MEMORY_LIMIT || j->bytes + size > MEMORY_LIMIT) return NULL;
    void *p = k_try_alloc(size);
    if (!p) return NULL;
    j->bytes += size + 32; /* many tiny ones must add up too */
    K_PUSH(j->owned, j->nowned, j->cowned, p);
    return p;
}

Bm *bm_new(Jb *j, i64 w, i64 h) {
    if (w < 0 || h < 0 || w > 1 << 24 || h > 1 << 24 || ((w + 7) >> 3) * h > (i64)1 << 26) return NULL;
    size_t stride = (size_t)((w + 7) >> 3);
    Bm *b = jb_alloc(j, sizeof(*b) + stride * (size_t)h + 1);
    if (!b) return NULL;
    b->w = (int)w, b->h = (int)h, b->stride = (int)stride;
    b->d = (u8 *)(b + 1);
    return b;
}

void bm_fill(Bm *b, int value) { memset(b->d, value ? 0xFF : 0, (size_t)b->stride * (size_t)b->h); }

void bm_compose(Bm *dst, const Bm *src, i64 x64, i64 y64, int op) {
    if (x64 >= dst->w || y64 >= dst->h || x64 + src->w <= 0 || y64 + src->h <= 0) return;
    int x = (int)x64, y = (int)y64;
    int x0 = K_MAX(x, 0), x1 = K_MIN(x + src->w, dst->w), y0 = K_MAX(y, 0), y1 = K_MIN(y + src->h, dst->h);
    int b0 = x0 >> 3, b1 = (x1 - 1) >> 3;
    u32 m0 = 0xFFu >> (x0 & 7), m1 = 0xFFu << (7 - ((x1 - 1) & 7));
    int shift = x & 7, first = (x - shift) / 8; /* byte of dst where the source starts */
    for (int r = y0; r < y1; r++) {
        const u8 *s = src->d + (size_t)(r - y) * (size_t)src->stride;
        u8 *d = dst->d + (size_t)r * (size_t)dst->stride;
        for (int b = b0; b <= b1; b++) {
            int i = b - first;
            u32 v = i < src->stride ? s[i] : 0;
            if (shift) v = (v | (i > 0 ? (u32)s[i - 1] << 8 : 0)) >> shift;
            u32 m = 0xFF;
            if (b == b0) m &= m0;
            if (b == b1) m &= m1;
            u32 o = d[b], n;
            switch (op) {
            case OP_AND: n = o & v; break;
            case OP_XOR: n = o ^ v; break;
            case OP_XNOR: n = ~(o ^ v); break;
            case OP_REPLACE: n = v; break;
            default: n = o | v; break;
            }
            d[b] = (u8)((o & ~m) | (n & m));
        }
    }
}

void bm_unpack(const Bm *b, int x0, int y, int n, u8 *out) {
    memset(out, 0, (size_t)n);
    if (y < 0 || y >= b->h) return;
    const u8 *s = b->d + (size_t)y * (size_t)b->stride;
    int a = K_MAX(0, x0), e = (int)K_MIN((i64)b->w, (i64)x0 + n);
    for (int x = a; x < e; x++) out[x - x0] = s[x >> 3] >> (7 - (x & 7)) & 1;
}

void bm_pack(Bm *b, int y, const u8 *row) {
    u8 *d = b->d + (size_t)y * (size_t)b->stride;
    for (int x = 0; x < b->w; x++) d[x >> 3] |= (u8)(row[x] << (7 - (x & 7)));
}
