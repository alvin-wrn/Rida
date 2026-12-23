/*
 * Code-blocks (T.800 annex D): bit planes from the top, three passes each, with
 * contexts taken from which neighbours are already significant.
 */
#include "jpx.h"

enum { /* what a coefficient knows about its neighbours and itself */
    N = 1, S = 2, W = 4, E = 8, NW = 16, NE = 32, SW = 64, SE = 128, AROUND = 255,
    NEG_N = 256, NEG_S = 512, NEG_W = 1024, NEG_E = 2048,
    SIGNIFICANT = 4096, VISITED = 8192, REFINED = 16384
};
enum { CTX_SIGN = 9, CTX_REFINE = 14, CTX_RUN = 17, CTX_UNIFORM = 18, CTX_COUNT };

#define MAX_AREA 4096
#define MAX_SIDE 1024

struct JpxBlockCoder {
    i32 value[MAX_AREA];
    u16 flag[MAX_AREA + 4 * MAX_SIDE + 4]; /* with a border of one */
    u8 zero[3][256];                       /* significance contexts: LL and LH, HL, HH */
    MqCtx cx[CTX_COUNT];
    int w, h, pitch, causal;
    const u8 *zc;
    Mq mq;
    /* Raw bits, for the lazy mode. */
    const u8 *p, *end;
    u32 byte;
    int left;
};

static int zero_context(int f, int band) {
    int h = !!(f & W) + !!(f & E), v = !!(f & N) + !!(f & S), d = !!(f & NW) + !!(f & NE) + !!(f & SW) + !!(f & SE);
    if (band == 2) {
        int s = h + v;
        if (d >= 3) return 8;
        if (d == 2) return s ? 7 : 6;
        if (d == 1) return 3 + K_MIN(s, 2);
        return K_MIN(s, 2);
    }
    if (band == 1) {
        int t = h;
        h = v, v = t;
    }
    if (h == 2) return 8;
    if (h == 1) return v ? 7 : d ? 6 : 5;
    if (v) return 2 + v;
    return K_MIN(d, 2);
}

JpxBlockCoder *jpx_block_new(void) {
    JpxBlockCoder *b = k_alloc(sizeof(*b));
    for (int k = 0; k < 3; k++)
        for (int f = 0; f < 256; f++) b->zero[k][f] = (u8)zero_context(f, k);
    return b;
}

void jpx_block_free(JpxBlockCoder *b) { k_free(b); }

static void reset_contexts(JpxBlockCoder *b) {
    memset(b->cx, 0, sizeof(b->cx));
    b->cx[0] = 4 << 1;
    b->cx[CTX_RUN] = 3 << 1;
    b->cx[CTX_UNIFORM] = 46 << 1;
}

static int raw_bit(JpxBlockCoder *b) {
    if (!b->left) {
        b->left = b->byte == 0xFF ? 7 : 8;
        b->byte = b->p < b->end ? *b->p++ : 0xFF;
    }
    return b->byte >> --b->left & 1;
}

static int read_sign(JpxBlockCoder *b, int f) {
    /* Horizontal and vertical neighbours vote: +1 positive, -1 negative. */
    int h = (f & W ? (f & NEG_W ? -1 : 1) : 0) + (f & E ? (f & NEG_E ? -1 : 1) : 0);
    int v = (f & N ? (f & NEG_N ? -1 : 1) : 0) + (f & S ? (f & NEG_S ? -1 : 1) : 0);
    h = K_CLAMP(h, -1, 1), v = K_CLAMP(v, -1, 1);
    int flip = h < 0 || (h == 0 && v < 0);
    if (flip) h = -h, v = -v;
    return mq_decode(&b->mq, &b->cx[CTX_SIGN + (h ? 3 + v : v)]) ^ flip;
}

static void set_significant(JpxBlockCoder *b, u16 *f, i32 *value, int plane, int negative) {
    int p = b->pitch;
    *value = negative ? -(3 << plane) : 3 << plane;
    f[0] |= SIGNIFICANT;
    f[-p - 1] |= SE, f[-p + 1] |= SW, f[p - 1] |= NE, f[p + 1] |= NW;
    f[-p] |= (u16)(S | (negative ? NEG_S : 0));
    f[p] |= (u16)(N | (negative ? NEG_N : 0));
    f[-1] |= (u16)(E | (negative ? NEG_E : 0));
    f[1] |= (u16)(W | (negative ? NEG_W : 0));
}

/* In the causal mode a stripe does not look at the next one. */
static inline int seen(const JpxBlockCoder *b, int f, int y) {
    return b->causal && (y & 3) == 3 ? f & ~(S | SW | SE | NEG_S) : f;
}

#define EACH_COLUMN_OF_STRIPES           \
    for (int y0 = 0; y0 < b->h; y0 += 4) \
        for (int x = 0, y1 = K_MIN(y0 + 4, b->h); x < b->w; x++)
#define CELL(x, y) (b->flag + (size_t)((y) + 1) * (size_t)b->pitch + (x) + 1)

static void significance_pass(JpxBlockCoder *b, int plane, int raw) {
    EACH_COLUMN_OF_STRIPES {
        u16 *f = CELL(x, y0);
        for (int y = y0; y < y1; y++, f += b->pitch) {
            int s = seen(b, *f, y);
            if (*f & SIGNIFICANT || !(s & AROUND)) continue;
            *f |= VISITED;
            if (raw ? raw_bit(b) : mq_decode(&b->mq, &b->cx[b->zc[s & AROUND]]))
                set_significant(b, f, &b->value[y * b->w + x], plane, raw ? raw_bit(b) : read_sign(b, s));
        }
    }
}

static void refinement_pass(JpxBlockCoder *b, int plane, int raw) {
    EACH_COLUMN_OF_STRIPES {
        u16 *f = CELL(x, y0);
        for (int y = y0; y < y1; y++, f += b->pitch) {
            if ((*f & (SIGNIFICANT | VISITED)) != SIGNIFICANT) continue;
            int ctx = *f & REFINED ? CTX_REFINE + 2 : seen(b, *f, y) & AROUND ? CTX_REFINE + 1 : CTX_REFINE;
            int bit = raw ? raw_bit(b) : mq_decode(&b->mq, &b->cx[ctx]);
            i32 *v = &b->value[y * b->w + x], d = bit ? 1 << plane : -(1 << plane);
            *v += *v < 0 ? -d : d;
            *f |= REFINED;
        }
    }
}

static void cleanup_pass(JpxBlockCoder *b, int plane) {
    EACH_COLUMN_OF_STRIPES {
        u16 *f = CELL(x, y0);
        int y = y0, known = 0;
        if (y1 - y0 == 4) { /* a quiet column is coded as a run */
            int any = f[0] | f[b->pitch] | f[2 * b->pitch] | seen(b, f[3 * b->pitch], 3);
            if (!(any & (AROUND | SIGNIFICANT | VISITED))) {
                if (!mq_decode(&b->mq, &b->cx[CTX_RUN])) continue;
                int run = mq_decode(&b->mq, &b->cx[CTX_UNIFORM]) << 1;
                run |= mq_decode(&b->mq, &b->cx[CTX_UNIFORM]);
                y += run, f += run * b->pitch;
                known = 1;
            }
        }
        for (; y < y1; y++, f += b->pitch) {
            if (!(*f & (SIGNIFICANT | VISITED))) {
                int s = seen(b, *f, y);
                if (known || mq_decode(&b->mq, &b->cx[b->zc[s & AROUND]]))
                    set_significant(b, f, &b->value[y * b->w + x], plane, read_sign(b, s));
            }
            known = 0;
        }
    }
    for (int i = 0; i < b->pitch * (b->h + 2); i++) b->flag[i] &= (u16)~VISITED;
}

const i32 *jpx_block_decode(JpxBlockCoder *b, const u8 *d, size_t n, const JpxSegment *seg, int nseg, int w, int h,
                            int planes, int band, int style) {
    static const u8 table_of[4] = {0, 1, 0, 2};
    if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE || w * h > MAX_AREA || planes < 1 || planes > 30) return NULL;
    b->w = w, b->h = h, b->pitch = w + 2;
    b->causal = !!(style & STYLE_CAUSAL);
    b->zc = b->zero[table_of[band & 3]];
    memset(b->value, 0, (size_t)(w * h) * sizeof(i32));
    memset(b->flag, 0, (size_t)(w + 2) * (size_t)(h + 2) * sizeof(u16));
    reset_contexts(b);
    int pass = 0, plane = planes - 1, kind = 2; /* the first pass is a cleanup */
    for (int i = 0; i < nseg; i++) {
        size_t len = K_MIN(seg[i].len, n);
        int raw = style & STYLE_BYPASS && pass >= 10 && kind != 2;
        if (raw) b->p = d, b->end = d + len, b->left = 0, b->byte = 0;
        else mq_init(&b->mq, d, len);
        for (int k = 0; k < seg[i].passes; k++, pass++) {
            if (plane < 0) return b->value;
            if (!raw && mq_eof(&b->mq)) return b->value; /* truncated: keep what is there */
            if (kind == 0) significance_pass(b, plane, raw);
            else if (kind == 1) refinement_pass(b, plane, raw);
            else {
                cleanup_pass(b, plane);
                if (style & STYLE_SEGMENTATION)
                    for (int q = 0; q < 4; q++) mq_decode(&b->mq, &b->cx[CTX_UNIFORM]);
                plane--;
            }
            kind = (kind + 1) % 3;
            if (style & STYLE_RESET) reset_contexts(b);
        }
        d += len, n -= len;
    }
    return b->value;
}
