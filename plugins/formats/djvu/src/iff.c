/* EA IFF 85 chunks, the container of every DjVu file. */
#include "djvu.h"

int iff_open(Chunks *it, const u8 *d, size_t n, char type[5]) {
    memset(type, 0, 5);
    if (n >= 4 && !memcmp(d, "AT&T", 4)) d += 4, n -= 4;
    if (n < 12 || memcmp(d, "FORM", 4)) return 0;
    size_t size = k_be32(d + 4);
    memcpy(type, d + 8, 4);
    it->p = d + 12;
    it->end = d + 8 + K_CLAMP(size, 4, n - 8);
    return 1;
}

int iff_next(Chunks *it, Chunk *c) {
    if (it->end - it->p < 8) return 0;
    size_t left = (size_t)(it->end - it->p) - 8, n = k_be32(it->p + 4);
    memcpy(c->id, it->p, 4);
    c->id[4] = 0;
    c->d = it->p + 8;
    c->n = K_MIN(n, left);
    it->p += 8 + K_MIN(c->n + (c->n & 1), left); /* chunks start at even offsets */
    return 1;
}

int chunk_payload(const Chunk *c, KBuf *out) {
    if (c->id[3] == 'z') return bzz_decode(c->d, c->n, out, (size_t)1 << 26);
    k_buf_append(out, c->d, c->n);
    return 1;
}
