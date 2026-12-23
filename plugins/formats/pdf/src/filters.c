/* The simple stream filters (ISO 32000-1, 7.4). Deflate lives in the kit. */
#include "doc.h"

#include <stdlib.h>

int filter_hex(const u8 *s, size_t n, KBuf *out) {
    int hi = -1;
    k_buf_reserve(out, n / 2 + 1);
    for (size_t i = 0; i < n; i++) {
        int c = s[i], v;
        if (c == '>') break;
        if (c >= '0' && c <= '9') v = c - '0';
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') v = (c | 32) - 'a' + 10;
        else continue;
        if (hi < 0) {
            hi = v;
        } else {
            k_buf_byte(out, (u8)(hi << 4 | v));
            hi = -1;
        }
    }
    if (hi >= 0) k_buf_byte(out, (u8)(hi << 4));
    return 1;
}

int filter_85(const u8 *s, size_t n, KBuf *out) {
    u32 v = 0;
    int k = 0;
    size_t i = 0;
    k_buf_reserve(out, n / 5 * 4 + 8);
    if (n > 1 && s[0] == '<' && s[1] == '~') i = 2;
    for (; i < n && s[i] != '~'; i++) {
        int c = s[i];
        if (c == 'z' && !k) {
            k_buf_append(out, "\0\0\0\0", 4);
        } else if (c >= '!' && c <= 'u') {
            v = v * 85 + (u32)(c - '!');
            if (++k == 5) {
                u8 b[4] = {(u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v};
                k_buf_append(out, b, 4);
                v = 0;
                k = 0;
            }
        }
    }
    if (k > 1) {
        for (int j = k; j < 5; j++) v = v * 85 + 84;
        for (int j = 0; j < k - 1; j++) k_buf_byte(out, (u8)(v >> (24 - 8 * j)));
    }
    return 1;
}

int filter_runlength(const u8 *s, size_t n, KBuf *out, size_t limit) {
    for (size_t i = 0; i < n;) {
        int l = s[i++];
        if (l == 128) return 1;
        if (limit && out->len > limit) return 0;
        if (l < 128) {
            size_t c = K_MIN((size_t)l + 1, n - i);
            k_buf_append(out, s + i, c);
            i += c;
        } else if (i < n) {
            k_buf_reserve(out, 128);
            memset(out->data + out->len, s[i++], (size_t)(257 - l));
            out->len += (size_t)(257 - l);
        }
    }
    return 1;
}

int filter_lzw(const u8 *s, size_t n, int early, KBuf *out, size_t limit) {
    /* Every code stands for a piece of the output already produced. */
    struct { size_t at; u32 len; } *t = k_alloc(4097 * sizeof(*t));
    int next = 258, bits = 9, prev = -1, ok = 1;
    u32 acc = 0, have = 0;
    size_t prev_at = 0, i = 0;
    for (;;) {
        while (have < (u32)bits && i < n) acc = acc << 8 | s[i++], have += 8;
        if (have < (u32)bits) break;
        int code = (int)(acc >> (have - (u32)bits) & ((1u << bits) - 1));
        have -= (u32)bits;
        if (code == 257) break;
        if (code == 256) {
            next = 258;
            bits = 9;
            prev = -1;
            continue;
        }
        size_t at = out->len;
        if (limit && at > limit) {
            ok = 0;
            break;
        }
        if (code < 256) {
            k_buf_byte(out, (u8)code);
        } else if (prev >= 0 && (code < next || (code == next && next < 4096))) {
            /* a code used while being defined is the previous string plus its first byte */
            size_t from = code < next ? t[code].at : prev_at;
            u32 len = code < next ? t[code].len : (u32)(at - prev_at) + 1;
            k_buf_reserve(out, len);
            u8 *q = out->data + at;
            for (u32 k = 0; k < len; k++) q[k] = out->data[from + k];
            out->len += len;
        } else {
            ok = 0;
            break;
        }
        if (prev >= 0 && next < 4096) {
            t[next].at = prev_at;
            t[next].len = (u32)(at - prev_at) + 1;
            next++;
        }
        if (next + early >= 1 << bits && bits < 12) bits++;
        prev = code;
        prev_at = at;
    }
    k_free(t);
    return ok;
}

static u8 paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (u8)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

static void tiff_row(u8 *r, int colors, int bpc, int columns, size_t row) {
    if (bpc == 8) {
        for (size_t i = (size_t)colors; i < row; i++) r[i] = (u8)(r[i] + r[i - (size_t)colors]);
    } else if (bpc == 16) {
        for (size_t i = (size_t)colors * 2; i + 1 < row; i += 2) {
            u32 v = (u32)k_be16(r + i) + k_be16(r + i - colors * 2);
            r[i] = (u8)(v >> 8);
            r[i + 1] = (u8)v;
        }
    } else {
        int prev[32] = {0}, mask = (1 << bpc) - 1;
        size_t bit = 0;
        for (int x = 0; x < columns; x++) {
            for (int c = 0; c < colors; c++, bit += (size_t)bpc) {
                int shift = 8 - bpc - (int)(bit & 7);
                u8 *q = r + (bit >> 3);
                prev[c] = (prev[c] + (*q >> shift)) & mask;
                *q = (u8)((*q & ~(mask << shift)) | prev[c] << shift);
            }
        }
    }
}

void filter_predictor(KBuf *b, int predictor, int colors, int bpc, int columns) {
    if (colors < 1 || colors > 32 || columns < 1 || columns > 1 << 26) return;
    if (bpc != 1 && bpc != 2 && bpc != 4 && bpc != 8 && bpc != 16) return;
    size_t bpp = (size_t)K_MAX(colors * bpc / 8, 1), row = ((size_t)colors * (size_t)bpc * (size_t)columns + 7) / 8;
    if (predictor == 2) {
        for (size_t at = 0; at + row <= b->len; at += row) tiff_row(b->data + at, colors, bpc, columns, row);
        return;
    }
    /* PNG: rows shrink by their leading tag, so this works in place */
    const u8 *s = b->data, *end = b->data + b->len;
    u8 *d = b->data, *up = NULL;
    while (s < end) {
        int tag = *s++;
        size_t n = K_MIN(row, (size_t)(end - s));
        for (size_t i = 0; i < n; i++) {
            int l = i >= bpp ? d[i - bpp] : 0, u = up ? up[i] : 0, ul = up && i >= bpp ? up[i - bpp] : 0;
            int v = s[i];
            switch (tag) {
            case 1: v += l; break;
            case 2: v += u; break;
            case 3: v += (l + u) / 2; break;
            case 4: v += paeth(l, u, ul); break;
            default: break;
            }
            d[i] = (u8)v;
        }
        up = d;
        d += n;
        s += n;
    }
    b->len = (size_t)(d - b->data);
}
