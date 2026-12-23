/* VP8 key frames, the lossy format of WebP (RFC 6386). */
#include "vp8.h"

enum { MARGIN = 16 }; /* bytes a decoder may read ahead before the data is taken as finished */

/* ---- arithmetic decoder ---------------------------------------------------------- */

typedef struct Bool {
    const u8 *p, *end;
    u64 value;
    u32 range;
    int bits; /* there are 8 more than this in `value` */
    int past; /* bytes invented after the end */
} Bool;

static void start(Bool *b, const u8 *p, size_t n) {
    memset(b, 0, sizeof(*b));
    b->p = p;
    b->end = p + n;
    b->range = 255;
    b->bits = -8;
}

static int bit(Bool *b, int prob) {
    if (b->bits < 0) {
        for (; b->bits <= 40; b->bits += 8) {
            b->value <<= 8;
            if (b->p < b->end) b->value |= *b->p++;
            else b->past++;
        }
    }
    u32 split = 1 + (((b->range - 1) * (u32)prob) >> 8);
    u64 at = (u64)split << b->bits;
    int v = b->value >= at;
    if (v) {
        b->range -= split;
        b->value -= at;
    } else {
        b->range = split;
    }
    int shift = __builtin_clz(b->range) - 24;
    b->range <<= shift;
    b->bits -= shift;
    return v;
}

static int number(Bool *b, int n) {
    int v = 0;
    while (n--) v = v << 1 | bit(b, 128);
    return v;
}
static int number_signed(Bool *b, int n) {
    int v = number(b, n);
    return bit(b, 128) ? -v : v;
}
static int optional(Bool *b, int n) { return bit(b, 128) ? number_signed(b, n) : 0; }

/* ---- decoder ------------------------------------------------------------------------ */

typedef struct Quant { int y1[2], y2[2], uv[2]; } Quant; /* DC, AC */

typedef struct Vp8 {
    KVp8Frame *f;
    Bool head, part[8];
    int nparts;
    int segmented, segment_map, segment_abs, segment_q[4], segment_level[4];
    u8 segment_prob[3];
    int simple, level, sharpness, use_delta, delta_ref, delta_mode;
    Quant quant[4];
    u8 coef[4][8][3][11];
    int can_skip, skip_prob;
    u8 (*above)[9], left[9]; /* whether blocks had coefficients: Y 4, U 2, V 2, Y2 1 */
    u8 *modes, left_modes[4]; /* of the 4x4 blocks above and to the left */
    KVp8Filter *filters;
} Vp8;

enum { B_DC, B_TM, B_VE, B_HE, B_LD, B_RD, B_VR, B_VL, B_HD, B_HU, WHOLE = -1 };

typedef struct Block { /* a macroblock */
    int segment, skip, chroma;
    int whole;    /* mode of the 16x16 luma, or -1 */
    u8 mode[16];  /* of each 4x4 otherwise */
    int16_t c[25 * 16];
} Block;

int k_vp8_size(const u8 *d, size_t n, int *w, int *h) {
    if (n < 10 || (d[0] & 1) || k_be24(d + 3) != 0x9D012A) return 0;
    *w = k_le16(d + 6) & 0x3FFF; /* the other two bits ask for a larger display */
    *h = k_le16(d + 8) & 0x3FFF;
    return *w > 0 && *h > 0;
}

static void read_segments(Vp8 *v, Bool *b) {
    memset(v->segment_prob, 255, sizeof(v->segment_prob));
    v->segmented = bit(b, 128);
    if (!v->segmented) return;
    v->segment_map = bit(b, 128);
    if (bit(b, 128)) {
        v->segment_abs = bit(b, 128);
        for (int i = 0; i < 4; i++) v->segment_q[i] = optional(b, 7);
        for (int i = 0; i < 4; i++) v->segment_level[i] = optional(b, 6);
    }
    for (int i = 0; i < 3 && v->segment_map; i++)
        if (bit(b, 128)) v->segment_prob[i] = (u8)number(b, 8);
}

static void read_filter(Vp8 *v, Bool *b) {
    v->simple = bit(b, 128);
    v->level = number(b, 6);
    v->sharpness = number(b, 3);
    v->use_delta = bit(b, 128);
    if (!v->use_delta || !bit(b, 128)) return;
    for (int i = 0; i < 8; i++) { /* only the first of each four matters in a key frame */
        int d = optional(b, 6);
        if (i == 0) v->delta_ref = d;
        if (i == 4) v->delta_mode = d;
    }
}

static void read_quant(Vp8 *v, Bool *b) {
    int base = number(b, 7), d[5];
    for (int i = 0; i < 5; i++) d[i] = optional(b, 4); /* Y DC, Y2 DC, Y2 AC, UV DC, UV AC */
#define Q(i) K_CLAMP(q + (i), 0, 127)
    for (int s = 0; s < 4; s++) {
        int q = !v->segmented ? base : v->segment_q[s] + (v->segment_abs ? 0 : base);
        Quant *z = &v->quant[s];
        z->y1[0] = k_vp8_dc[Q(d[0])];
        z->y1[1] = k_vp8_ac[Q(0)];
        z->y2[0] = k_vp8_dc[Q(d[1])] * 2;
        z->y2[1] = K_MAX(k_vp8_ac[Q(d[2])] * 155 / 100, 8);
        z->uv[0] = K_MIN(k_vp8_dc[Q(d[3])], 132);
        z->uv[1] = k_vp8_ac[Q(d[4])];
    }
}

static int read_parts(Vp8 *v, int count, const u8 *d, size_t n) {
    size_t at = (size_t)(count - 1) * 3;
    if (at > n) return 0;
    v->nparts = count;
    for (int i = 0; i < count; i++) {
        size_t len = i < count - 1 ? (size_t)(d[i * 3] | d[i * 3 + 1] << 8 | d[i * 3 + 2] << 16) : n - at;
        len = K_MIN(len, n - at); /* what is missing is read as zeros */
        start(&v->part[i], d + at, len);
        at += len;
    }
    return 1;
}

/* ---- modes ----------------------------------------------------------------------------- */

static int read_block_mode(Bool *b, const u8 *p) {
    if (!bit(b, p[0])) return B_DC;
    if (!bit(b, p[1])) return B_TM;
    if (!bit(b, p[2])) return B_VE;
    if (!bit(b, p[3])) {
        if (!bit(b, p[4])) return B_HE;
        return bit(b, p[5]) ? B_VR : B_RD;
    }
    if (!bit(b, p[6])) return B_LD;
    if (!bit(b, p[7])) return B_VL;
    return bit(b, p[8]) ? B_HU : B_HD;
}

static void read_modes(Vp8 *v, Block *k, int mx) {
    static const u8 same_as[4] = {B_DC, B_VE, B_HE, B_TM}; /* what neighbours see of a 16x16 mode */
    Bool *b = &v->head;
    u8 *up = v->modes + mx * 4;
    k->segment = 0;
    if (v->segment_map) k->segment = bit(b, v->segment_prob[0]) ? 2 + bit(b, v->segment_prob[2]) : bit(b, v->segment_prob[1]);
    k->skip = v->can_skip && bit(b, v->skip_prob);
    if (bit(b, 145)) {
        k->whole = bit(b, 156) ? (bit(b, 128) ? K_VP8_TM : K_VP8_H) : (bit(b, 163) ? K_VP8_V : K_VP8_DC);
        memset(up, same_as[k->whole], 4);
        memset(v->left_modes, same_as[k->whole], 4);
    } else {
        k->whole = WHOLE;
        for (int i = 0; i < 16; i++) {
            int m = read_block_mode(b, k_vp8_block_modes + (up[i & 3] * 10 + v->left_modes[i >> 2]) * 9);
            k->mode[i] = up[i & 3] = v->left_modes[i >> 2] = (u8)m;
        }
    }
    k->chroma = !bit(b, 142) ? K_VP8_DC : !bit(b, 114) ? K_VP8_V : bit(b, 183) ? K_VP8_TM : K_VP8_H;
}

/* ---- coefficients -------------------------------------------------------------------------- */

static int large(Bool *b, const u8 *p) {
    static const u8 tail[4][12] = {{173, 148, 140}, {176, 155, 140, 135}, {180, 157, 141, 134, 130},
                                   {254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129}};
    if (!bit(b, p[3])) return !bit(b, p[4]) ? 2 : 3 + bit(b, p[5]);
    if (!bit(b, p[6])) {
        if (!bit(b, p[7])) return 5 + bit(b, 159);
        int hi = bit(b, 165);
        return 7 + 2 * hi + bit(b, 145);
    }
    int hi = bit(b, p[8]), k = 2 * hi + bit(b, p[9 + hi]), v = 0;
    for (const u8 *t = tail[k]; *t; t++) v = v * 2 + bit(b, *t);
    return v + 3 + (8 << k);
}

/* Reads one block from coefficient `i` on. Returns where it ends. */
static int coefficients(Bool *b, u8 (*prob)[3][11], int context, const int *q, int i, int16_t *out) {
    static const u8 zigzag[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
    static const u8 band[17] = {0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0};
    const u8 *p = prob[band[i]][context];
    for (; i < 16; i++) {
        if (!bit(b, p[0])) return i;
        while (!bit(b, p[1])) {
            if (++i == 16) return 16;
            p = prob[band[i]][0];
        }
        int v = 1;
        if (bit(b, p[2])) v = large(b, p);
        p = prob[band[i + 1]][v > 1 ? 2 : 1];
        out[zigzag[i]] = (int16_t)((bit(b, 128) ? -v : v) * q[i > 0]);
    }
    return 16;
}

/* Returns whether there was anything. `many` tells it for each block. */
static int residual(Vp8 *v, Block *k, int mx, Bool *b) {
    const Quant *q = &v->quant[k->segment];
    u8 *up = v->above[mx], *left = v->left;
    int any = 0, first = 0, kind = 3;
    memset(k->c, 0, sizeof(k->c));
    if (k->whole >= 0) {
        int16_t *y2 = k->c + 24 * 16;
        int n = coefficients(b, v->coef[1], up[8] + left[8], q->y2, 0, y2);
        up[8] = left[8] = n > 0;
        if (n) k_vp8_iwht(y2, k->c);
        first = 1;
        kind = 0;
    }
    for (int i = 0; i < 16; i++) {
        u8 *a = &up[i & 3], *l = &left[i >> 2];
        int n = coefficients(b, v->coef[kind], *a + *l, q->y1, first, k->c + i * 16);
        *a = *l = n > first;
        any |= n > 1 || k->c[i * 16];
    }
    for (int i = 0; i < 8; i++) {
        u8 *a = &up[4 + (i >> 2) * 2 + (i & 1)], *l = &left[4 + (i >> 2) * 2 + (i >> 1 & 1)];
        int n = coefficients(b, v->coef[2], *a + *l, q->uv, 0, k->c + (16 + i) * 16);
        *a = *l = n > 0;
        any |= n > 0;
    }
    return any;
}

/* ---- pixels -------------------------------------------------------------------------------- */

static void add_block(const int16_t *c, u8 *p, int stride) {
    for (int i = 0; i < 16; i++) {
        if (!c[i]) continue;
        k_vp8_idct(c, p, stride);
        return;
    }
}

static void rebuild(const Vp8 *v, const Block *k, int mx, int my, int any) {
    const KVp8Frame *f = v->f;
    int s = f->stride[0];
    u8 *p = f->plane[0] + my * 16 * s + mx * 16;
    if (k->whole >= 0) {
        k_vp8_predict(p, s, 16, k->whole, mx > 0, my > 0);
        for (int i = 0; i < 16 && any; i++) add_block(k->c + i * 16, p + (i >> 2) * 4 * s + (i & 3) * 4, s);
    } else {
        u8 corner[4]; /* what is to the right of the macroblock comes from the one above */
        if (my && mx == f->mbw - 1) memset(corner, p[15 - s], 4);
        else memcpy(corner, p + 16 - s, 4);
        for (int i = 0; i < 16; i++) {
            u8 *q = p + (i >> 2) * 4 * s + (i & 3) * 4;
            k_vp8_predict4(q, s, k->mode[i], (i & 3) == 3 ? corner : q + 4 - s);
            if (any) add_block(k->c + i * 16, q, s);
        }
    }
    for (int c = 1; c < 3; c++) {
        s = f->stride[c];
        p = f->plane[c] + my * 8 * s + mx * 8;
        k_vp8_predict(p, s, 8, k->chroma, mx > 0, my > 0);
        for (int i = 0; i < 4 && any; i++) add_block(k->c + (12 + c * 4 + i) * 16, p + (i >> 1) * 4 * s + (i & 1) * 4, s);
    }
}

static KVp8Filter filter_for(const Vp8 *v, const Block *k, int any) {
    KVp8Filter f = {0, 0, 0, 0};
    int level = v->level;
    if (!level) return f;
    if (v->segmented) level = v->segment_level[k->segment] + (v->segment_abs ? 0 : level);
    if (v->use_delta) level += v->delta_ref + (k->whole < 0 ? v->delta_mode : 0);
    level = K_CLAMP(level, 0, 63);
    int inner = level >> (v->sharpness > 4 ? 2 : v->sharpness > 0);
    if (v->sharpness) inner = K_MIN(inner, 9 - v->sharpness);
    f.level = (u8)level;
    f.inner_limit = (u8)K_MAX(inner, 1);
    f.hev = level >= 40 ? 2 : level >= 15;
    f.inside = k->whole < 0 || any;
    return f;
}

/* Planes with a row above and a column to the left of what the format says is
 * there: 127 and 129. */
static int make_planes(KVp8Frame *f) {
    size_t size[3], total = 0;
    for (int k = 0; k < 3; k++) {
        int unit = k ? 8 : 16;
        f->stride[k] = f->mbw * unit + 32;
        size[k] = (size_t)f->stride[k] * (size_t)(f->mbh * unit + 1);
        total += size[k];
    }
    f->mem = k_try_alloc(total);
    if (!f->mem) return 0;
    u8 *m = f->mem;
    for (int k = 0; k < 3; m += size[k++]) {
        int s = f->stride[k];
        f->plane[k] = m + s + 16;
        memset(m, 127, (size_t)s);
        for (int y = 0; y < f->mbh * (k ? 8 : 16); y++) f->plane[k][y * s - 1] = 129;
    }
    return 1;
}

static void read_header(Vp8 *v, const u8 *rest, size_t n) {
    Bool *b = &v->head;
    number(b, 2); /* colour space, clamping: always needed here */
    read_segments(v, b);
    read_filter(v, b);
    if (!read_parts(v, 1 << number(b, 2), rest, n)) {
        v->nparts = 0;
        return;
    }
    read_quant(v, b);
    bit(b, 128); /* about the frames that follow */
    u8 *c = &v->coef[0][0][0][0];
    for (int i = 0; i < 4 * 8 * 3 * 11; i++) c[i] = bit(b, k_vp8_coef_update[i]) ? (u8)number(b, 8) : k_vp8_coef[i];
    v->can_skip = bit(b, 128);
    if (v->can_skip) v->skip_prob = number(b, 8);
}

int k_vp8_decode(KVp8Frame *f, const u8 *d, size_t n) {
    memset(f, 0, sizeof(*f));
    if (!k_vp8_size(d, n, &f->w, &f->h)) return 0;
    size_t first = (size_t)(d[0] | d[1] << 8 | d[2] << 16) >> 5;
    d += 10;
    n -= 10;
    if (first > n) return 0;
    f->mbw = (f->w + 15) >> 4;
    f->mbh = (f->h + 15) >> 4;
    Vp8 *v = k_alloc(sizeof(*v));
    v->f = f;
    start(&v->head, d, first);
    read_header(v, d + first, n - first);
    int ok = v->nparts && v->head.past <= MARGIN && make_planes(f);
    if (ok) {
        Block *k = k_alloc(sizeof(*k));
        v->above = k_alloc((size_t)f->mbw * sizeof(*v->above));
        v->modes = k_alloc((size_t)f->mbw * 4);
        v->filters = k_alloc((size_t)f->mbw * (size_t)f->mbh * sizeof(*v->filters));
        for (int y = 0; y < f->mbh; y++) {
            Bool *b = &v->part[y & (v->nparts - 1)];
            memset(v->left, 0, sizeof(v->left));
            memset(v->left_modes, B_DC, sizeof(v->left_modes));
            if (v->head.past > MARGIN || b->past > MARGIN) break; /* cut short: what there is will do */
            for (int x = 0; x < f->mbw; x++) {
                int any = 0;
                read_modes(v, k, x);
                if (!k->skip) {
                    any = residual(v, k, x, b);
                } else {
                    memset(v->above[x], 0, k->whole < 0 ? 8 : 9);
                    memset(v->left, 0, k->whole < 0 ? 8 : 9);
                }
                rebuild(v, k, x, y, any);
                v->filters[y * f->mbw + x] = filter_for(v, k, any);
            }
        }
        k_vp8_filter(f, v->filters, v->simple);
        k_free(v->filters);
        k_free(v->modes);
        k_free(v->above);
        k_free(k);
    }
    k_free(v);
    return ok;
}
