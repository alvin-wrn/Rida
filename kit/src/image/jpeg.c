/* JPEG: baseline, extended and progressive Huffman, 8 bits, 1/3/4 components. */
#include "codecs.h"

typedef struct Huff {
    u16 fast[512]; /* length << 8 | symbol, 9-bit prefix */
    int maxcode[18], delta[17];
    u8 values[256];
    int valid;
} Huff;

typedef struct Comp {
    int id, h, v, tq, td, ta;
    int bw, bh;        /* blocks, padded to whole MCUs */
    int cw, ch;        /* blocks actually covering the component */
    int pred;
    i32 pad;
    int16_t *coef;
    u8 *px;
} Comp;

typedef struct Jpeg {
    const u8 *p, *end;
    u32 acc;
    int bits, marker;
    int w, h, ncomp, hmax, vmax, mcux, mcuy, progressive, restart, adobe;
    int ss, se, ah, al, eobrun;
    u16 q[4][64];
    Huff dc[4], ac[4];
    Comp c[4];
} Jpeg;

static const u8 zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                              41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                              30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static void fill(Jpeg *j) {
    while (j->bits <= 24) {
        u32 b = 0;
        if (!j->marker && j->p < j->end) {
            b = *j->p++;
            if (b == 0xFF) {
                while (j->p < j->end && *j->p == 0xFF) j->p++;
                int m = j->p < j->end ? *j->p++ : 0xD9;
                if (m) j->marker = m, b = 0;
            }
        }
        j->acc |= b << (24 - j->bits);
        j->bits += 8;
    }
}

static int get(Jpeg *j, int n) {
    if (!n) return 0;
    if (j->bits < n) fill(j);
    int v = (int)(j->acc >> (32 - n));
    j->acc <<= n;
    j->bits -= n;
    return v;
}

static int extend(int v, int n) { return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }

static int symbol(Jpeg *j, const Huff *h) {
    if (j->bits < 16) fill(j);
    int f = h->fast[j->acc >> 23];
    if (f) {
        j->acc <<= f >> 8;
        j->bits -= f >> 8;
        return f & 255;
    }
    int code = (int)(j->acc >> 16);
    for (int l = 10; l <= 16; l++) {
        if (code < h->maxcode[l]) {
            int i = (code >> (16 - l)) + h->delta[l];
            j->acc <<= l;
            j->bits -= l;
            return h->values[i & 255];
        }
    }
    j->acc <<= 16;
    j->bits -= 16;
    return 0;
}

static void build(Huff *h, const u8 *counts, const u8 *vals, int n) {
    memset(h, 0, sizeof(*h));
    memcpy(h->values, vals, (size_t)n);
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        h->delta[l] = k - code;
        for (int i = 0; i < counts[l - 1] && k < n; i++, k++, code++) {
            if (l > 9) continue;
            int at = code << (9 - l);
            for (int f = 0; f < 1 << (9 - l) && at + f < 512; f++) h->fast[at + f] = (u16)(l << 8 | vals[k]);
        }
        h->maxcode[l] = code << (16 - l);
        code <<= 1;
    }
    h->valid = 1;
}

static void baseline(Jpeg *j, Comp *c, int16_t *b) {
    int t = symbol(j, &j->dc[c->td]) & 15;
    c->pred += extend(get(j, t), t);
    b[0] = (int16_t)c->pred;
    for (int k = 1; k < 64; k++) {
        int rs = symbol(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
        if (!s) {
            if (r < 15) break;
            k += 15;
            continue;
        }
        k += r;
        if (k > 63) break;
        b[zigzag[k]] = (int16_t)extend(get(j, s), s);
    }
}

static void prog_dc(Jpeg *j, Comp *c, int16_t *b) {
    if (j->ah) {
        if (get(j, 1)) b[0] = (int16_t)(b[0] | 1 << j->al);
        return;
    }
    int t = symbol(j, &j->dc[c->td]) & 15;
    c->pred += extend(get(j, t), t);
    b[0] = (int16_t)(c->pred * (1 << j->al));
}

static void prog_ac(Jpeg *j, Comp *c, int16_t *b) {
    const Huff *h = &j->ac[c->ta];
    int k = j->ss, bit = 1 << j->al;
    if (!j->ah) {
        if (j->eobrun) {
            j->eobrun--;
            return;
        }
        for (; k <= j->se; k++) {
            int rs = symbol(j, h), r = rs >> 4, s = rs & 15;
            if (!s) {
                if (r < 15) {
                    j->eobrun = (1 << r) - 1 + get(j, r);
                    break;
                }
                k += 15;
                continue;
            }
            k += r;
            if (k > 63) break;
            b[zigzag[k]] = (int16_t)(extend(get(j, s), s) * bit);
        }
        return;
    }
    if (!j->eobrun) {
        while (k <= j->se) {
            int rs = symbol(j, h), r = rs >> 4, s = rs & 15, v = 0;
            if (s) {
                v = get(j, 1) ? bit : -bit;
            } else if (r < 15) {
                j->eobrun = (1 << r) + get(j, r);
                break;
            }
            for (; k <= j->se; k++) {
                int16_t *q = &b[zigzag[k]];
                if (*q) {
                    if (get(j, 1) && !(*q & bit)) *q = (int16_t)(*q + (*q > 0 ? bit : -bit));
                } else if (r-- == 0) {
                    if (v) *q = (int16_t)v;
                    k++;
                    break;
                }
            }
            if (j->marker && !j->bits) break;
        }
    }
    if (j->eobrun) {
        for (; k <= j->se; k++) {
            int16_t *q = &b[zigzag[k]];
            if (*q && get(j, 1) && !(*q & bit)) *q = (int16_t)(*q + (*q > 0 ? bit : -bit));
        }
        j->eobrun--;
    }
}

static void block(Jpeg *j, Comp *c, int bx, int by) {
    if (bx >= c->bw || by >= c->bh) return;
    int16_t *b = c->coef + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64;
    if (!j->progressive) baseline(j, c, b);
    else if (!j->ss) prog_dc(j, c, b);
    else prog_ac(j, c, b);
}

/* Returns 1 to go on, 0 when the scan data ran out. */
static int restart(Jpeg *j) {
    j->bits = 0;
    j->acc = 0;
    j->eobrun = 0;
    for (int i = 0; i < j->ncomp; i++) j->c[i].pred = 0;
    if (!j->marker) {
        while (j->p + 1 < j->end && !(j->p[0] == 0xFF && j->p[1] && j->p[1] != 0xFF)) j->p++;
        if (j->p + 1 >= j->end) return 0;
        j->marker = j->p[1];
        j->p += 2;
    }
    if (j->marker < 0xD0 || j->marker > 0xD7) return 0;
    j->marker = 0;
    return 1;
}

static void scan(Jpeg *j, Comp **sc, int n) {
    int count = 0;
    j->bits = 0;
    j->acc = 0;
    j->marker = 0;
    j->eobrun = 0;
    for (int i = 0; i < n; i++) sc[i]->pred = 0;
    int nx = n == 1 ? sc[0]->cw : j->mcux, ny = n == 1 ? sc[0]->ch : j->mcuy;
    for (int y = 0; y < ny; y++) {
        for (int x = 0; x < nx; x++) {
            if (j->restart && count == j->restart) {
                if (!restart(j)) return;
                count = 0;
            }
            count++;
            if (n == 1) {
                block(j, sc[0], x, y);
                continue;
            }
            for (int i = 0; i < n; i++)
                for (int v = 0; v < sc[i]->v; v++)
                    for (int h = 0; h < sc[i]->h; h++) block(j, sc[i], x * sc[i]->h + h, y * sc[i]->v + v);
        }
    }
}

/* 13-bit fixed point AAN-free inverse DCT (Loeffler, 11 multiplications). */
#define FX(x) ((int)((x)*8192 + 0.5))
static void idct1(const int *s, int st, int *o, int os, int round, int shift) {
    int p2 = s[2 * st], p3 = s[6 * st], p1 = (p2 + p3) * FX(0.541196100);
    int t2 = p1 - p3 * FX(1.847759065), t3 = p1 + p2 * FX(0.765366865);
    int t0 = (s[0] + s[4 * st]) * 8192, t1 = (s[0] - s[4 * st]) * 8192;
    int x0 = t0 + t3 + round, x3 = t0 - t3 + round, x1 = t1 + t2 + round, x2 = t1 - t2 + round;
    t0 = s[7 * st], t1 = s[5 * st], t2 = s[3 * st], t3 = s[st];
    p3 = t0 + t2;
    int p4 = t1 + t3, p5 = (p3 + p4) * FX(1.175875602);
    p1 = t0 + t3, p2 = t1 + t2;
    t0 *= FX(0.298631336), t1 *= FX(2.053119869), t2 *= FX(3.072711026), t3 *= FX(1.501321110);
    p1 = p5 - p1 * FX(0.899976223), p2 = p5 - p2 * FX(2.562915447);
    p3 *= -FX(1.961570560), p4 *= -FX(0.390180644);
    t3 += p1 + p4, t2 += p2 + p3, t1 += p2 + p4, t0 += p1 + p3;
    o[0] = (x0 + t3) >> shift, o[7 * os] = (x0 - t3) >> shift;
    o[os] = (x1 + t2) >> shift, o[6 * os] = (x1 - t2) >> shift;
    o[2 * os] = (x2 + t1) >> shift, o[5 * os] = (x2 - t1) >> shift;
    o[3 * os] = (x3 + t0) >> shift, o[4 * os] = (x3 - t0) >> shift;
}

static void idct(const int16_t *b, const u16 *q, u8 *out, int stride) {
    int s[64], t[64], r[8], ac = 0;
    for (int i = 0; i < 64; i++) {
        s[i] = K_CLAMP(b[i] * q[i], -32768, 32767);
        ac |= i ? s[i] : 0;
    }
    if (!ac) {
        int v = K_CLAMP(((s[0] + 4) >> 3) + 128, 0, 255);
        for (int y = 0; y < 8; y++) memset(out + y * stride, v, 8);
        return;
    }
    for (int i = 0; i < 8; i++) idct1(s + i, 8, t + i, 8, 1 << 10, 11);
    for (int y = 0; y < 8; y++) {
        idct1(t + y * 8, 1, r, 1, 1 << 17, 18);
        for (int x = 0; x < 8; x++) out[y * stride + x] = (u8)K_CLAMP(r[x] + 128, 0, 255);
    }
}

static int frame(Jpeg *j, const u8 *s, size_t len) {
    if (len < 6 || s[0] != 8 || j->ncomp) return 0;
    j->h = k_be16(s + 1);
    j->w = k_be16(s + 3);
    int n = s[5];
    if (!j->w || !j->h || (n != 1 && n != 3 && n != 4) || len < 6 + (size_t)n * 3) return 0;
    j->hmax = j->vmax = 1;
    for (int i = 0; i < n; i++) {
        Comp *c = &j->c[i];
        c->id = s[6 + i * 3];
        c->h = s[7 + i * 3] >> 4;
        c->v = s[7 + i * 3] & 15;
        c->tq = s[8 + i * 3] & 3;
        if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4) return 0;
        j->hmax = K_MAX(j->hmax, c->h);
        j->vmax = K_MAX(j->vmax, c->v);
    }
    if (n == 1) j->c[0].h = j->c[0].v = j->hmax = j->vmax = 1;
    j->mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax);
    j->mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
    for (int i = 0; i < n; i++) {
        Comp *c = &j->c[i];
        c->bw = j->mcux * c->h;
        c->bh = j->mcuy * c->v;
        c->cw = ((j->w * c->h + j->hmax - 1) / j->hmax + 7) / 8;
        c->ch = ((j->h * c->v + j->vmax - 1) / j->vmax + 7) / 8;
        c->coef = k_try_alloc((size_t)c->bw * (size_t)c->bh * 64 * sizeof(int16_t));
        if (!c->coef) return 0;
    }
    j->ncomp = n;
    return 1;
}

static int parse(Jpeg *j) {
    int scans = 0;
    for (;;) {
        int m = j->marker;
        j->marker = 0;
        if (!m) {
            while (j->p + 1 < j->end && !(j->p[0] == 0xFF && j->p[1] && j->p[1] != 0xFF)) j->p++;
            if (j->p + 1 >= j->end) return scans > 0;
            m = j->p[1];
            j->p += 2;
        }
        if (m == 0xD9) return scans > 0;
        if (m == 0xD8 || m == 1 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (j->end - j->p < 2) return scans > 0;
        size_t len = k_be16(j->p);
        if (len < 2 || len > (size_t)(j->end - j->p)) return scans > 0;
        const u8 *s = j->p + 2, *e = j->p + len;
        j->p = e;
        if (m == 0xDB) {
            while (s < e) {
                int wide = *s >> 4, t = *s & 3;
                s++;
                if (e - s < (wide ? 128 : 64)) break;
                for (int i = 0; i < 64; i++) j->q[t][zigzag[i]] = wide ? k_be16(s + i * 2) : s[i];
                s += wide ? 128 : 64;
            }
        } else if (m == 0xC4) {
            while (e - s >= 17) {
                int n = 0, t = *s;
                for (int i = 1; i <= 16; i++) n += s[i];
                if (n > 256 || e - s < 17 + n) break;
                build(t >> 4 ? &j->ac[t & 3] : &j->dc[t & 3], s + 1, s + 17, n);
                s += 17 + n;
            }
        } else if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            j->progressive = m == 0xC2;
            if (!frame(j, s, (size_t)(e - s))) return 0;
        } else if (m == 0xDD && e - s >= 2) {
            j->restart = k_be16(s);
        } else if (m == 0xEE && e - s >= 12 && !memcmp(s, "Adobe", 5)) {
            j->adobe = s[11];
        } else if (m == 0xDA) {
            Comp *sc[4];
            int n = e > s ? s[0] : 0;
            if (!j->ncomp || n < 1 || n > j->ncomp || e - s < 4 + n * 2) return scans > 0;
            for (int i = 0; i < n; i++) {
                sc[i] = NULL;
                for (int k = 0; k < j->ncomp; k++)
                    if (j->c[k].id == s[1 + i * 2]) sc[i] = &j->c[k];
                if (!sc[i]) return scans > 0;
                sc[i]->td = s[2 + i * 2] >> 4 & 3;
                sc[i]->ta = s[2 + i * 2] & 3;
            }
            j->ss = s[1 + n * 2];
            j->se = K_MIN(s[2 + n * 2], 63);
            j->ah = s[3 + n * 2] >> 4;
            j->al = s[3 + n * 2] & 15;
            scan(j, sc, n);
            scans++;
        } else if (m >= 0xC3 && m <= 0xCF && m != 0xC8 && m != 0xCC) {
            return 0; /* lossless, hierarchical or arithmetic */
        }
    }
}

/* Horizontal/vertical upsampling with linear weights between sample centres. */
static void upsample_row(const Jpeg *j, const Comp *c, int y, u8 *out) {
    int stride = c->bw * 8;
    int sw = (j->w * c->h + j->hmax - 1) / j->hmax, sh = (j->h * c->v + j->vmax - 1) / j->vmax;
    if (c->h == j->hmax && c->v == j->vmax) {
        memcpy(out, c->px + (size_t)y * (size_t)stride, (size_t)j->w);
        return;
    }
    int fy = (int)(((2 * (i64)y + 1) * c->v * 128) / j->vmax) - 128;
    int y0 = fy >> 8, ty = fy & 255, y1 = K_CLAMP(y0 + 1, 0, sh - 1);
    y0 = K_CLAMP(y0, 0, sh - 1);
    const u8 *a = c->px + (size_t)y0 * (size_t)stride, *b = c->px + (size_t)y1 * (size_t)stride;
    for (int x = 0; x < j->w; x++) {
        int fx = (2 * x + 1) * c->h * 128 / j->hmax - 128;
        int x0 = fx >> 8, tx = fx & 255, x1 = K_CLAMP(x0 + 1, 0, sw - 1);
        x0 = K_CLAMP(x0, 0, sw - 1);
        int p = a[x0] * (256 - tx) + a[x1] * tx, q = b[x0] * (256 - tx) + b[x1] * tx;
        out[x] = (u8)((p * (256 - ty) + q * ty + 32768) >> 16);
    }
}

static u8 clamp8(int v) { return (u8)K_CLAMP(v, 0, 255); }

u8 *k_jpeg_decode(const u8 *data, size_t n, int transform, int *w, int *h, int *comps) {
    Jpeg *j = k_alloc(sizeof(*j));
    u8 *out = NULL;
    j->p = data;
    j->end = data + n;
    j->adobe = -1;
    if (!parse(j)) goto done;
    for (int i = 0; i < j->ncomp; i++) {
        Comp *c = &j->c[i];
        c->px = k_try_alloc((size_t)c->bw * (size_t)c->bh * 64);
        if (!c->px) goto done;
        for (int y = 0; y < c->bh; y++)
            for (int x = 0; x < c->bw; x++)
                idct(c->coef + ((size_t)y * (size_t)c->bw + (size_t)x) * 64, j->q[c->tq],
                     c->px + ((size_t)y * (size_t)c->bw * 8 + (size_t)x) * 8, c->bw * 8);
        k_free(c->coef);
        c->coef = NULL;
    }
    int nc = j->ncomp, ycc;
    if (j->adobe >= 0) ycc = j->adobe != 0;
    else if (transform >= 0) ycc = transform;
    else ycc = nc == 3 && !(j->c[0].id == 'R' && j->c[1].id == 'G' && j->c[2].id == 'B');
    if (nc == 1) ycc = 0;
    out = k_try_alloc((size_t)j->w * (size_t)j->h * (size_t)nc);
    if (!out) goto done;
    u8 *line = k_alloc((size_t)j->w * 4);
    for (int y = 0; y < j->h; y++) {
        u8 *o = out + (size_t)y * (size_t)j->w * (size_t)nc;
        for (int i = 0; i < nc; i++) upsample_row(j, &j->c[i], y, line + (size_t)j->w * (size_t)i);
        for (int x = 0; x < j->w; x++, o += nc) {
            for (int i = 0; i < nc; i++) o[i] = line[(size_t)j->w * (size_t)i + (size_t)x];
            if (ycc) {
                int Y = o[0] * 65536 + 32768, cb = o[1] - 128, cr = o[2] - 128;
                o[0] = clamp8((Y + 91881 * cr) >> 16);
                o[1] = clamp8((Y - 22554 * cb - 46802 * cr) >> 16);
                o[2] = clamp8((Y + 116130 * cb) >> 16);
            }
            /* Adobe writes CMYK inverted; report ink amounts */
            if (nc == 4 && j->adobe >= 0)
                for (int i = 0; i < 4; i++) o[i] = (u8)(255 - o[i]);
        }
    }
    k_free(line);
    *w = j->w;
    *h = j->h;
    *comps = nc;
done:
    for (int i = 0; i < 4; i++) {
        k_free(j->c[i].coef);
        k_free(j->c[i].px);
    }
    k_free(j);
    return out;
}
