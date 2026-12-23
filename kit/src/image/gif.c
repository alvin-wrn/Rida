/* GIF: first frame. */
#include "codecs.h"

KImage *k_gif_decode(const u8 *d, size_t n) {
    int w = k_le16(d + 6), h = k_le16(d + 8), transparent = -1;
    size_t i = 13;
    const u8 *global = NULL;
    int nglobal = 0;
    if (d[10] & 0x80) {
        nglobal = 2 << (d[10] & 7);
        global = d + i;
        i += (size_t)nglobal * 3;
    }
    while (i < n && d[i] == 0x21) {
        if (i + 6 < n && d[i + 1] == 0xF9 && (d[i + 3] & 1)) transparent = d[i + 6];
        i += 2;
        while (i < n && d[i]) i += (size_t)d[i] + 1;
        i++;
    }
    if (i + 10 >= n || d[i] != 0x2C) return NULL;
    int fx = k_le16(d + i + 1), fy = k_le16(d + i + 3), fw = k_le16(d + i + 5), fh = k_le16(d + i + 7), flags = d[i + 9];
    i += 10;
    const u8 *pal = global;
    int npal = nglobal;
    if (flags & 0x80) {
        npal = 2 << (flags & 7);
        pal = d + i;
        i += (size_t)npal * 3;
    }
    if (!pal || i + 1 >= n || !fw || !fh || (size_t)(pal - d) + (size_t)npal * 3 > n) return NULL;
    KImage *im = k_image_new(w ? w : fw, h ? h : fh);
    if (!im) return NULL;
    im->opaque = transparent < 0 && !fx && !fy && fw >= im->w && fh >= im->h;

    int min = d[i++];
    if (min < 1 || min > 11) return im;
    struct { u16 prev; u8 c, first; u16 len; } *tab = k_alloc(4096 * sizeof(*tab));
    int clear = 1 << min, end = clear + 1, next = end + 1, size = min + 1, prev = -1;
    for (int k = 0; k < clear; k++) tab[k].c = tab[k].first = (u8)k, tab[k].len = 1;
    u32 acc = 0;
    int bits = 0;
    size_t pos = 0, total = (size_t)fw * (size_t)fh;
    static const u8 start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
    int row = 0, pass = 0, done = 0;
    u8 *str = k_alloc(4097);
    while (!done && i < n && d[i]) {
        size_t block = d[i++], stop = K_MIN(i + block, n);
        while (i < stop && !done) {
            acc |= (u32)d[i++] << bits;
            bits += 8;
            while (bits >= size) {
                int code = (int)(acc & ((1u << size) - 1));
                acc >>= size;
                bits -= size;
                if (code == clear) {
                    next = end + 1;
                    size = min + 1;
                    prev = -1;
                    continue;
                }
                if (code == end || code > next || (prev < 0 && code >= clear)) {
                    done = 1;
                    break;
                }
                int src = code;
                if (prev >= 0 && next < 4096) {
                    tab[next].prev = (u16)prev;
                    tab[next].first = tab[prev].first;
                    tab[next].len = (u16)(tab[prev].len + 1);
                    tab[next].c = code == next ? tab[prev].first : tab[code].first;
                    next++;
                    if (next == 1 << size && size < 12) size++;
                } else if (code >= next) {
                    done = 1;
                    break;
                }
                int len = tab[src].len;
                for (int k = len; k--; src = tab[src].prev) str[k] = tab[src].c;
                prev = code;
                for (int k = 0; k < len && pos < total; k++, pos++) {
                    int x = (int)(pos % (size_t)fw);
                    if (!x && pos) {
                        row += flags & 0x40 ? step[pass] : 1;
                        while ((flags & 0x40) && row >= fh && pass < 3) row = start[++pass];
                    }
                    int px = fx + x, py = fy + row;
                    if (px < im->w && py < im->h && str[k] < npal && str[k] != transparent) {
                        const u8 *q = pal + str[k] * 3;
                        im->px[(size_t)py * (size_t)im->w + (size_t)px] = 0xFF000000u | (u32)q[0] << 16 | (u32)q[1] << 8 | q[2];
                    }
                }
                if (pos >= total) done = 1;
            }
        }
        i = stop;
    }
    k_free(str);
    k_free(tab);
    return im;
}
