/* WOFF 1.0: rebuilds the sfnt it wraps. (WOFF 2 needs Brotli: not yet.) */
#include "sfnt.h"

#include "kit/io.h"

u8 *k_woff_unpack(const u8 *d, size_t n, size_t *size) {
    if (n < 44) return NULL;
    int count = k_be16(d + 12);
    if (n < 44 + (size_t)count * 20) return NULL;
    KBuf out = {0};
    k_buf_append(&out, d + 4, 4);
    u8 head[8] = {(u8)(count >> 8), (u8)count};
    k_buf_append(&out, head, 8);
    size_t dir = out.len;
    k_buf_reserve(&out, (size_t)count * 16);
    memset(out.data + out.len, 0, (size_t)count * 16);
    out.len += (size_t)count * 16;
    for (int i = 0; i < count; i++) {
        const u8 *e = d + 44 + i * 20;
        size_t off = k_be32(e + 4), comp = k_be32(e + 8), orig = k_be32(e + 12), at = out.len;
        if (off > n || comp > n - off || orig > ((size_t)1 << 28)) goto bad;
        if (comp < orig) {
            if (!k_zlib_inflate(d + off, comp, &out, orig + 64)) goto bad;
        } else {
            k_buf_append(&out, d + off, comp);
        }
        size_t len = out.len - at;
        while (out.len & 3) k_buf_byte(&out, 0);
        u8 *r = out.data + dir + i * 16;
        memcpy(r, e, 4);
        for (int k = 0; k < 4; k++) {
            r[8 + k] = (u8)(at >> (24 - 8 * k));
            r[12 + k] = (u8)(len >> (24 - 8 * k));
        }
    }
    *size = out.len;
    return out.data;
bad:
    k_buf_free(&out);
    return NULL;
}
