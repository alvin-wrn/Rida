/*
 * Checks of the picture codecs shared by the plugins. The data is made here by
 * small encoders written from the recommendations, slow and direct on purpose:
 * they share no logic with the decoders. The sources are included, not linked,
 * so that the tests need nothing but the kit.
 */
#include "../plugins/shared/codecs/ccitt.c"
#include "../plugins/shared/codecs/mq.c"
#include "../plugins/shared/codecs/jbig2_bitmap.c"
#include "../plugins/shared/codecs/jbig2_huffman.c"
#include "../plugins/shared/codecs/jbig2_generic.c"
#include "../plugins/shared/codecs/jbig2_symbols.c"
#include "../plugins/shared/codecs/jbig2_halftone.c"
#include "../plugins/shared/codecs/jbig2.c"
#include "../plugins/shared/codecs/jpx_wavelet.c"
#include "../plugins/shared/codecs/jpx_block.c"
#include "../plugins/shared/codecs/jpx_tile.c"
#include "../plugins/shared/codecs/jpx.c"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, failures;
#define CHECK(x) check(!!(x), __LINE__, #x, "")
#define CHECK_CASE(x, name) check(!!(x), __LINE__, #x, name)

static void check(int ok, int line, const char *what, const char *name) {
    checks++;
    if (!ok) failures++, printf("FAIL codecs_test.c:%d  %s  %s\n", line, what, name);
}

static u32 seed = 12345;
static u32 rnd(void) {
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return seed;
}

/* ---- test pictures ------------------------------------------------------- */

static Jb jb; /* owns every bitmap of the tests */

static void put(Bm *b, int x, int y, int v) {
    u8 m = (u8)(0x80 >> (x & 7)), *p = &b->d[y * b->stride + (x >> 3)];
    *p = (u8)(v ? *p | m : *p & ~m);
}

/* Blobs, lines and a little noise: like a bad scan. */
static Bm *drawing(int w, int h) {
    Bm *b = bm_new(&jb, w, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int v = (x / 7 + y / 5) % 4 == 0 && (x * x + y * y) % 37 < 30;
            if (y % 23 == 11) v = 1;
            if (y > h / 2 && y < h / 2 + 9) v = 0;
            if (rnd() % 97 == 0) v ^= 1;
            put(b, x, y, v);
        }
    return b;
}

static int same(const Bm *a, const Bm *b) {
    if (!a || !b || a->w != b->w || a->h != b->h) return 0;
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++)
            if (bm_get(a, x, y) != bm_get(b, x, y)) return 0;
    return 1;
}

/* ---- bit writer ---------------------------------------------------------- */

typedef struct Out {
    KBuf b;
    int free; /* bits left in the last byte */
} Out;

static void w_bits(Out *o, u32 v, int n) {
    while (n--) {
        if (!o->free) k_buf_byte(&o->b, 0), o->free = 8;
        o->free--;
        o->b.data[o->b.len - 1] |= (u8)((v >> n & 1) << o->free);
    }
}
static void w_code(Out *o, const char *s) {
    for (; *s; s++) w_bits(o, (u32)(*s - '0'), 1);
}
static void w_align(Out *o) { o->free = 0; }
static void w_u32(KBuf *b, u32 v) {
    for (int i = 24; i >= 0; i -= 8) k_buf_byte(b, (u8)(v >> i));
}
static void w_u16(KBuf *b, u32 v) { k_buf_byte(b, (u8)(v >> 8)), k_buf_byte(b, (u8)v); }

/* ---- fax ----------------------------------------------------------------- */

static void fax_run(Out *o, int color, int run) {
    const char *const *codes = color ? black_codes : white_codes;
    for (; run >= 2560; run -= 2560) w_code(o, long_codes[12]);
    if (run >= 1792) w_code(o, long_codes[(run - 1792) / 64]), run %= 64;
    else if (run >= 64) w_code(o, codes[63 + run / 64]), run %= 64;
    w_code(o, codes[run]);
}

static int next_change(const Bm *b, int x, int y) { /* first pixel after x that differs from it */
    int c = x < 0 ? 0 : bm_get(b, x, y);
    for (x++; x < b->w && bm_get(b, x, y) == c;) x++;
    return x;
}

static void fax_row_1d(Out *o, const Bm *b, int y) {
    int x = -1, color = 0, at = 0;
    while (at < b->w) {
        x = at;
        while (x < b->w && bm_get(b, x, y) == color) x++;
        fax_run(o, color, x - at);
        at = x, color ^= 1;
    }
}

static void fax_row_2d(Out *o, const Bm *b, int y) {
    static const char *const vertical[7] = {"0000010", "000010", "010", "1", "011", "000011", "0000011"};
    int a0 = -1, color = 0;
    while (a0 < b->w) {
        int a1 = a0 < 0 && bm_get(b, 0, y) ? 0 : next_change(b, a0, y);
        int b1 = a0 + 1;
        while (b1 < b->w && !(bm_get(b, b1, y - 1) != color && (b1 ? bm_get(b, b1 - 1, y - 1) : 0) == color)) b1++;
        int b2 = b1 < b->w ? next_change(b, b1, y - 1) : b->w;
        if (b2 < a1) {
            w_code(o, "0001");
            a0 = b2;
        } else if (abs(a1 - b1) <= 3) {
            w_code(o, vertical[a1 - b1 + 3]);
            a0 = a1, color ^= 1;
        } else {
            int a2 = a1 < b->w ? next_change(b, a1, y) : b->w;
            w_code(o, "001");
            fax_run(o, color, a1 - K_MAX(a0, 0));
            fax_run(o, !color, a2 - a1);
            a0 = a2;
        }
    }
}

static KBuf fax(const Bm *b, int k, int eol, int align) {
    Out o = {{0}, 0};
    for (int y = 0; y < b->h; y++) {
        int two_d = k < 0 || (k > 0 && y % k);
        if (align) w_align(&o);
        if (eol) w_code(&o, "000000000001");
        if (k > 0) w_bits(&o, !two_d, 1);
        if (two_d) fax_row_2d(&o, b, y);
        else fax_row_1d(&o, b, y);
    }
    for (int i = 0; i < (k < 0 ? 2 : eol ? 6 : 0); i++) {
        w_code(&o, "000000000001");
        if (k > 0) w_bits(&o, 1, 1);
    }
    return o.b;
}

static void test_fax(void) {
    static const int widths[] = {1, 8, 61, 1728, 5300};
    for (int i = 0; i < K_COUNT(widths); i++) {
        Bm *b = drawing(widths[i], 60);
        if (widths[i] == 5300)
            for (int x = 0; x < 5300; x++) put(b, x, 20, x > 20), put(b, x, 21, 0), put(b, x, 22, 1);
        for (int mode = 0; mode < 10; mode++) {
            static const int ks[10] = {-1, -1, 0, 0, 0, 4, 4, 0, -1, 4};
            int k = ks[mode], eol = mode == 3 || mode == 4 || mode == 5 || mode == 6 || mode == 9;
            int align = mode == 1 || mode == 7 || mode == 9;
            int rows = mode & 1 ? 0 : 60, got = 0;
            KBuf f = fax(b, k, eol, align);
            u8 *out = codec_ccitt_decode(f.data, f.len, k, b->w, rows, 1, align, eol, &got);
            Bm view = {b->w, got, b->stride, out};
            char name[64];
            snprintf(name, sizeof(name), "width %d mode %d rows %d", b->w, mode, got);
            CHECK_CASE(out && got == 60 && same(&view, b), name);
            k_free(out);
            k_buf_free(&f);
        }
    }
    double kraft[2] = {0, 0}; /* the codes leave room only for the all-zero prefixes */
    for (int i = 0; i < K_COUNT(white_codes); i++) {
        kraft[0] += pow(2, -(double)strlen(white_codes[i]));
        kraft[1] += pow(2, -(double)strlen(black_codes[i]));
    }
    CHECK(kraft[0] < 1 && kraft[0] > 0.98 && kraft[1] < 1 && kraft[1] > 0.98);
}

/* ---- MQ encoder (T.88 annex E.2) ----------------------------------------- */

typedef struct Enc {
    KBuf b; /* a dummy byte first */
    u32 a, c;
    int ct;
} Enc;

static void e_start(Enc *e) {
    memset(e, 0, sizeof(*e));
    k_buf_byte(&e->b, 0);
    e->a = 0x8000, e->ct = 12;
}

static void e_byte(Enc *e) {
    if (e->b.data[e->b.len - 1] != 0xFF && e->c >= 0x8000000) {
        e->b.data[e->b.len - 1]++;
        e->c &= 0x7FFFFFF;
    }
    if (e->b.data[e->b.len - 1] == 0xFF) {
        k_buf_byte(&e->b, (u8)(e->c >> 20));
        e->c &= 0xFFFFF, e->ct = 7;
    } else {
        k_buf_byte(&e->b, (u8)(e->c >> 19));
        e->c &= 0x7FFFF, e->ct = 8;
    }
}

static void e_bit(Enc *e, MqCtx *cx, int bit) {
    const MqState *s = &mq_states[*cx];
    e->a -= s->qe;
    if (bit == (*cx & 1)) {
        if (e->a & 0x8000) {
            e->c += s->qe;
            return;
        }
        if (e->a < s->qe) e->a = s->qe;
        else e->c += s->qe;
        *cx = s->likely;
    } else {
        if (e->a < s->qe) e->c += s->qe;
        else e->a = s->qe;
        *cx = s->unlikely;
    }
    do {
        e->a <<= 1, e->c <<= 1;
        if (!--e->ct) e_byte(e);
    } while (!(e->a & 0x8000));
}

/* Ends the run. The result starts after the dummy byte. */
static void e_end(Enc *e, int marker) {
    u32 t = e->c + e->a;
    e->c |= 0xFFFF;
    if (e->c >= t) e->c -= 0x8000;
    e->c <<= e->ct, e_byte(e);
    e->c <<= e->ct, e_byte(e);
    if (e->b.data[e->b.len - 1] == 0xFF) e->b.len--;
    if (marker) k_buf_byte(&e->b, 0xFF), k_buf_byte(&e->b, 0xAC);
}

static void e_int(Enc *e, IntCtx *c, i64 v) { /* JB_OOB too */
    static const struct { int prefix, nprefix, bits; i64 from; } kinds[6] = {
        {0, 1, 2, 0}, {2, 2, 4, 4}, {6, 3, 6, 20}, {14, 4, 8, 84}, {30, 5, 12, 340}, {31, 5, 32, 4436}};
    int sign = v < 0 || v == JB_OOB, k = 5;
    i64 m = v == JB_OOB ? 0 : v < 0 ? -v : v;
    while (m < kinds[k].from) k--;
    u64 word = (u64)sign << (kinds[k].nprefix + kinds[k].bits) | (u64)kinds[k].prefix << kinds[k].bits | (u64)(m - kinds[k].from);
    u32 prev = 1;
    for (int i = kinds[k].nprefix + kinds[k].bits; i >= 0; i--) {
        int bit = word >> i & 1;
        e_bit(e, &c->cx[prev], bit);
        prev = prev < 256 ? prev << 1 | (u32)bit : ((prev << 1 | (u32)bit) & 511) | 256;
    }
}

static void e_id(Enc *e, MqCtx *cx, u32 id, int len) {
    u32 prev = 1;
    while (len--) {
        int bit = id >> len & 1;
        e_bit(e, &cx[prev], bit);
        prev = prev << 1 | (u32)bit;
    }
}

static void test_mq(void) {
    /* The sequence of T.88 annex H.2. */
    static const u8 plain[32] = {0x00, 0x02, 0x00, 0x51, 0x00, 0x00, 0x00, 0xC0, 0x03, 0x52, 0x87, 0x2A, 0xAA, 0xAA, 0xAA, 0xAA,
                                 0x82, 0xC0, 0x20, 0x00, 0xFC, 0xD7, 0x9E, 0xF6, 0xBF, 0x7F, 0xED, 0x90, 0x4F, 0x46, 0xA3, 0xBF};
    static const u8 coded[30] = {0x84, 0xC7, 0x3B, 0xFC, 0xE1, 0xA1, 0x43, 0x04, 0x02, 0x20, 0x00, 0x00, 0x41, 0x0D, 0xBB,
                                 0x86, 0xF4, 0x31, 0x7F, 0xFF, 0x88, 0xFF, 0x37, 0x47, 0x1A, 0xDB, 0x6A, 0xDF, 0xFF, 0xAC};
    Mq m;
    MqCtx cx = 0;
    int ok = 1;
    mq_init(&m, coded, sizeof(coded));
    for (int i = 0; i < 256; i++) ok &= mq_decode(&m, &cx) == (plain[i / 8] >> (7 - i % 8) & 1);
    CHECK(ok);
    Enc e;
    e_start(&e);
    cx = 0;
    for (int i = 0; i < 256; i++) e_bit(&e, &cx, plain[i / 8] >> (7 - i % 8) & 1);
    e_end(&e, 1);
    CHECK(e.b.len == 31 && !memcmp(e.b.data + 1, coded, 30));
    k_buf_free(&e.b);

    static const i64 values[] = {0, 3, -3, 4, 19, -20, 83, 84, -339, 340, 4435, 4436, -100000, JB_OOB, 2000000000, 1, JB_OOB};
    IntCtx a = {{0}}, b = {{0}};
    e_start(&e);
    for (int i = 0; i < K_COUNT(values); i++) e_int(&e, &a, values[i]);
    e_end(&e, 1);
    mq_init(&m, e.b.data + 1, e.b.len - 1);
    for (int i = 0; i < K_COUNT(values); i++) CHECK(jb_int(&m, &b) == values[i]);
    k_buf_free(&e.b);
}

/* ---- JBIG2 encoder ------------------------------------------------------- */

/* The context pixels of each template, from bit 0 up; 99 = adaptive pixel. */
static const signed char near_pixels[4][16][2] = {
    {{-1, 0}, {-2, 0}, {-3, 0}, {-4, 0}, {99, 0}, {2, -1}, {1, -1}, {0, -1}, {-1, -1}, {-2, -1}, {99, 1}, {99, 2}, {1, -2}, {0, -2}, {-1, -2}, {99, 3}},
    {{-1, 0}, {-2, 0}, {-3, 0}, {99, 0}, {2, -1}, {1, -1}, {0, -1}, {-1, -1}, {-2, -1}, {2, -2}, {1, -2}, {0, -2}, {-1, -2}},
    {{-1, 0}, {-2, 0}, {99, 0}, {1, -1}, {0, -1}, {-1, -1}, {-2, -1}, {1, -2}, {0, -2}, {-1, -2}},
    {{-1, 0}, {-2, 0}, {-3, 0}, {-4, 0}, {99, 0}, {1, -1}, {0, -1}, {-1, -1}, {-2, -1}, {-3, -1}}};
static const int near_count[4] = {16, 13, 10, 10};
static const signed char usual_at[4][8] = {{3, -1, -3, -1, 2, -2, -2, -2}, {3, -1}, {2, -1}, {2, -1}};

static void e_generic(Enc *e, MqCtx *cx, const Bm *b, int t, int typical, const signed char *at) {
    static const u32 flag_ctx[4] = {0x9B25, 0x0795, 0x00E5, 0x0195};
    int was = 0;
    for (int y = 0; y < b->h; y++) {
        if (typical) {
            int equal = 1;
            for (int x = 0; x < b->w; x++) equal &= bm_get(b, x, y) == bm_get(b, x, y - 1);
            e_bit(e, &cx[flag_ctx[t]], equal != was);
            was = equal;
            if (equal) continue;
        }
        for (int x = 0; x < b->w; x++) {
            u32 c = 0;
            for (int i = 0; i < near_count[t]; i++) {
                int dx = near_pixels[t][i][0], dy = near_pixels[t][i][1];
                if (dx == 99) dx = at[dy * 2], dy = at[dy * 2 + 1];
                c |= (u32)bm_get(b, x + dx, y + dy) << i;
            }
            e_bit(e, &cx[c], bm_get(b, x, y));
        }
    }
}

static void e_refine(Enc *e, MqCtx *cx, const Bm *b, const Bm *r, int dx, int dy, int t, int typical, const signed char *at) {
    static const signed char own[2][4][2] = {{{-1, 0}, {1, -1}, {0, -1}, {99, 0}}, {{-1, 0}, {1, -1}, {0, -1}, {-1, -1}}};
    static const signed char ref[2][9][2] = {{{1, 1}, {0, 1}, {-1, 1}, {1, 0}, {0, 0}, {-1, 0}, {1, -1}, {0, -1}, {99, 1}},
                                             {{1, 1}, {0, 1}, {1, 0}, {0, 0}, {-1, 0}, {0, -1}}};
    int was = 0;
    for (int y = 0; y < b->h; y++) {
        int flat_ok = 1;
        if (typical) { /* may the row skip its flat pixels? */
            for (int x = 0; x < b->w; x++) {
                int sum = 0;
                for (int k = 0; k < 9; k++) sum += bm_get(r, x - dx + k % 3 - 1, y - dy + k / 3 - 1);
                if ((sum == 0 || sum == 9) && bm_get(b, x, y) != (sum == 9)) flat_ok = 0;
            }
            e_bit(e, &cx[t ? 0x80 : 0x100], flat_ok != was);
            was = flat_ok;
        }
        for (int x = 0; x < b->w; x++) {
            int sum = 0;
            for (int k = 0; k < 9; k++) sum += bm_get(r, x - dx + k % 3 - 1, y - dy + k / 3 - 1);
            if (typical && flat_ok && (sum == 0 || sum == 9)) continue;
            u32 c = 0;
            for (int i = 0; i < 4; i++) {
                int ox = own[t][i][0], oy = own[t][i][1];
                if (ox == 99) ox = at[0], oy = at[1];
                c |= (u32)bm_get(b, x + ox, y + oy) << i;
            }
            for (int i = 0; i < (t ? 6 : 9); i++) {
                int ox = ref[t][i][0], oy = ref[t][i][1];
                if (ox == 99) ox = at[2], oy = at[3];
                c |= (u32)bm_get(r, x - dx + ox, y - dy + oy) << (4 + i);
            }
            e_bit(e, &cx[c], bm_get(b, x, y));
        }
    }
}

static void segment(KBuf *f, u32 number, int type, const u32 *refs, int nrefs, const KBuf *data) {
    w_u32(f, number);
    k_buf_byte(f, (u8)type);
    if (nrefs <= 4) k_buf_byte(f, (u8)(nrefs << 5));
    else {
        w_u32(f, 7u << 29 | (u32)nrefs);
        for (int i = 0; i < (nrefs + 8) / 8; i++) k_buf_byte(f, 0);
    }
    for (int i = 0; i < nrefs; i++) k_buf_byte(f, (u8)refs[i]);
    k_buf_byte(f, 1);
    w_u32(f, (u32)data->len);
    k_buf_append(f, data->data, data->len);
}

static void page(KBuf *f, u32 w, u32 h, int flags, int striping) {
    KBuf d = {0};
    w_u32(&d, w), w_u32(&d, h), w_u32(&d, 0), w_u32(&d, 0);
    k_buf_byte(&d, (u8)flags), w_u16(&d, (u32)striping);
    segment(f, 100, SEG_PAGE, NULL, 0, &d);
    k_buf_free(&d);
}

static void region(KBuf *d, int w, int h, int x, int y, int op) {
    w_u32(d, (u32)w), w_u32(d, (u32)h), w_u32(d, (u32)x), w_u32(d, (u32)y);
    k_buf_byte(d, (u8)op);
}

static void add_run(KBuf *d, Enc *e) {
    e_end(e, 1);
    k_buf_append(d, e->b.data + 1, e->b.len - 1);
    k_buf_free(&e->b);
}

/* Decodes and compares; then breaks the stream in many ways. */
static void expect(const char *name, KBuf *f, const Bm *want) {
    u8 *out = codec_jbig2_decode(f->data, f->len, NULL, 0, want->w, want->h);
    Bm view = {want->w, want->h, want->stride, out};
    CHECK_CASE(out && same(&view, want), name);
    k_free(out);
    for (int i = 0; i < 60; i++) {
        u8 *copy = malloc(f->len); /* exact size: tools can catch an overrun */
        size_t n = i % 3 ? f->len : rnd() % f->len;
        memcpy(copy, f->data, f->len);
        if (n < f->len) copy = realloc(copy, n ? n : 1);
        for (int k = i % 3 ? 1 + (int)(rnd() % 4) : 0; k > 0 && n; k--) copy[rnd() % n] = (u8)rnd();
        k_free(codec_jbig2_decode(copy, n, NULL, 0, want->w, want->h));
        free(copy);
    }
    k_buf_free(f);
}

static void generic_segment(KBuf *f, u32 number, int type, const Bm *b, int x, int y, int op, int t, int typical,
                            const signed char *at) {
    KBuf d = {0};
    MqCtx *cx = k_alloc(GENERIC_CONTEXTS);
    Enc e;
    region(&d, b->w, b->h, x, y, op);
    k_buf_byte(&d, (u8)(t << 1 | typical << 3));
    k_buf_append(&d, at, t ? 2 : 8);
    e_start(&e);
    e_generic(&e, cx, b, t, typical, at);
    add_run(&d, &e);
    segment(f, number, type, NULL, 0, &d);
    k_buf_free(&d), k_free(cx);
}

static void test_generic(void) {
    static const signed char odd_at[8] = {-7, 0, 5, -3, -9, -6, 1, -4};
    Bm *b = drawing(133, 70);
    char name[64];
    for (int i = 0; i < 16; i++) {
        KBuf f = {0};
        int t = i & 3;
        page(&f, 133, 70, 0, 0);
        generic_segment(&f, 1, SEG_GENERIC + 2, b, 0, 0, OP_OR, t, i >> 2 & 1, i >> 3 ? odd_at : usual_at[t]);
        snprintf(name, sizeof(name), "generic template %d case %d", t, i);
        expect(name, &f, b);
    }
    KBuf f = {0}, d = {0}, g4 = fax(b, -1, 0, 0);
    page(&f, 133, 70, 0, 0);
    region(&d, 133, 70, 0, 0, OP_OR);
    k_buf_byte(&d, 1);
    k_buf_append(&d, g4.data, g4.len);
    segment(&f, 1, SEG_GENERIC + 2, NULL, 0, &d);
    expect("generic MMR", &f, b);

    /* Each operator, over a page that starts black, at places that stick out. */
    for (int op = 0; op <= 4; op++) {
        Bm *want = bm_new(&jb, 90, 80), *c = drawing(61, 33);
        bm_fill(want, 1);
        KBuf q = {0};
        page(&q, 90, 80, 4, 0);
        for (int k = 0; k < 2; k++) {
            int x = k ? 45 : -5, y = k ? 60 : 13;
            generic_segment(&q, (u32)k + 1, SEG_GENERIC + 3, c, x, y, op, 0, 0, usual_at[0]);
            for (int v = 0; v < 33; v++)
                for (int u = 0; u < 61; u++) {
                    if (x + u < 0 || x + u >= 90 || y + v >= 80) continue;
                    int o = bm_get(want, x + u, y + v), s = bm_get(c, u, v);
                    put(want, x + u, y + v, op == 0 ? o | s : op == 1 ? o & s : op == 2 ? o ^ s : op == 3 ? !(o ^ s) : s);
                }
        }
        snprintf(name, sizeof(name), "operator %d", op);
        expect(name, &q, want);
    }

    /* Unknown page height, stripes, and a region whose length is not given. */
    KBuf s = {0}, one = {0};
    page(&s, 133, 0xFFFFFFFF, 0, 0x8000 | 35);
    for (int k = 0; k < 2; k++) {
        Bm *half = bm_new(&jb, 133, 35);
        bm_compose(half, b, 0, -35 * k, OP_REPLACE);
        size_t from = s.len;
        generic_segment(&s, (u32)k + 1, SEG_GENERIC + 2, half, 0, 35 * k, OP_OR, 0, 0, usual_at[0]);
        if (!k) {
            memset(s.data + from + 7, 0xFF, 4);
            w_u32(&s, 35);
        }
        one.len = 0;
        w_u32(&one, (u32)(35 * k + 34));
        segment(&s, (u32)k + 10, 50, NULL, 0, &one);
    }
    expect("stripes", &s, b);
    k_buf_free(&d), k_buf_free(&g4), k_buf_free(&one);
}

static void test_refinement(void) {
    static const signed char odd_at[4] = {-3, -2, 4, 5}, usual[4] = {-1, -1, -1, -1};
    Bm *b = drawing(75, 50), *r = bm_new(&jb, 75, 50);
    bm_compose(r, b, 0, 0, OP_REPLACE);
    for (int i = 0; i < 40; i++) put(r, (int)(rnd() % 75), (int)(rnd() % 50), (int)(rnd() & 1));
    for (int i = 0; i < 16; i++) {
        int t = i & 1, typical = i >> 1 & 1, intermediate = i >> 2 & 1;
        const signed char *at = i >> 3 ? odd_at : usual;
        KBuf f = {0}, d = {0};
        u32 refs[1] = {1};
        MqCtx *cx = k_alloc(REFINE_CONTEXTS);
        Enc e;
        page(&f, 75, 50, 0, 0);
        generic_segment(&f, 1, intermediate ? SEG_GENERIC : SEG_GENERIC + 2, r, 0, 0, OP_OR, 0, 0, usual_at[0]);
        region(&d, 75, 50, 0, 0, OP_REPLACE);
        k_buf_byte(&d, (u8)(t | typical << 1));
        if (!t) k_buf_append(&d, at, 4);
        e_start(&e);
        e_refine(&e, cx, b, r, 0, 0, t, typical, at);
        add_run(&d, &e);
        segment(&f, 2, SEG_REFINEMENT + 2, refs, intermediate, &d);
        char name[64];
        snprintf(name, sizeof(name), "refinement case %d", i);
        expect(name, &f, b);
        k_buf_free(&d), k_free(cx);
    }
}

/* Writes a value with a prefix code; the shortest line that holds it. */
static void h_value(Out *o, const Huff *h, i64 v) {
    for (int len = 1; len <= 32; len++)
        for (int i = 0; i < h->count[len]; i++) {
            const HuffLine *l = &h->line[h->order[h->start[len] + i]];
            i64 off = l->kind == 1 ? l->low - v : v - l->low;
            if (v == JB_OOB ? l->kind != 3 : l->kind == 3 || off < 0 || off >= (i64)1 << l->range) continue;
            w_bits(o, (u32)(h->first[len] + i), len);
            if (l->kind != 3) w_bits(o, (u32)off, l->range);
            return;
        }
    CHECK(!"value has no code");
}

typedef struct Stamp { int id, x, y, refine; } Stamp;
#define NSYM 5
#define NSTAMP 9
static const Stamp stamps[NSTAMP] = {{0, 3, 10, 0}, {1, 14, 11, 0}, {2, 30, 9, 1}, {0, 44, 10, 0}, {4, 60, 8, 0},
                                     {3, 5, 41, 0}, {3, 20, 40, 1}, {1, 33, 43, 0}, {2, 50, 40, 0}};

static Bm *glyph(int i) { return drawing(9 + i * 2, i < 3 ? 12 : 17); }

/* A dictionary of five symbols in two height classes. */
static void symbol_segment(KBuf *f, u32 number, Bm **sym, int huffman, int mmr) {
    KBuf d = {0};
    int template = huffman ? 0 : 1;
    w_u16(&d, (u32)(huffman | template << 10));
    if (!huffman) k_buf_append(&d, usual_at[1], 2);
    w_u32(&d, NSYM), w_u32(&d, NSYM);
    if (huffman) {
        const Huff *dh = huff_standard(&jb, 4), *dw = huff_standard(&jb, 2), *b_1 = huff_standard(&jb, 1);
        Out o = {{0}, 0};
        for (int k = 0; k < 2; k++) {
            int from = k ? 3 : 0, to = k ? NSYM : 3, w = 0, total = 0, h = sym[from]->h;
            h_value(&o, dh, k ? h - sym[0]->h : h);
            for (int i = from; i < to; i++) h_value(&o, dw, sym[i]->w - w), w = sym[i]->w, total += w;
            h_value(&o, dw, JB_OOB);
            Bm *all = bm_new(&jb, total, h);
            for (int i = from, x = 0; i < to; x += sym[i++]->w) bm_compose(all, sym[i], x, 0, OP_OR);
            KBuf g4 = fax(all, -1, 0, 0);
            h_value(&o, b_1, mmr ? (i64)g4.len : 0);
            w_align(&o);
            if (mmr) k_buf_append(&o.b, g4.data, g4.len);
            else k_buf_append(&o.b, all->d, (size_t)all->stride * (size_t)h);
            k_buf_free(&g4);
        }
        h_value(&o, b_1, 0), h_value(&o, b_1, NSYM);
        k_buf_append(&d, o.b.data, o.b.len);
        k_buf_free(&o.b);
    } else {
        struct { IntCtx dh, dw, ex; } *cx = k_alloc(sizeof(*cx));
        MqCtx *gb = k_alloc(GENERIC_CONTEXTS);
        Enc e;
        e_start(&e);
        for (int k = 0; k < 2; k++) {
            int w = 0;
            e_int(&e, &cx->dh, k ? sym[3]->h - sym[0]->h : sym[0]->h);
            for (int i = k ? 3 : 0; i < (k ? NSYM : 3); i++) {
                e_int(&e, &cx->dw, sym[i]->w - w), w = sym[i]->w;
                e_generic(&e, gb, sym[i], template, 0, usual_at[1]);
            }
            e_int(&e, &cx->dw, JB_OOB);
        }
        e_int(&e, &cx->ex, 0), e_int(&e, &cx->ex, NSYM);
        add_run(&d, &e);
        k_free(cx), k_free(gb);
    }
    segment(f, number, SEG_SYMBOLS, NULL, 0, &d);
    k_buf_free(&d);
}

/* The stamps in two strips, with any corner, turned or not, plain or refined. */
static Bm *text_segment(KBuf *f, Bm **sym, int huffman, int corner, int turned, int refine, int custom, u32 table_ref) {
    static const signed char at[4] = {-1, -1, -1, -1};
    int W = turned ? 80 : 100, H = turned ? 100 : 80, log_strips = 2;
    Bm *want = bm_new(&jb, W, H);
    KBuf d = {0}, runs = {0};
    region(&d, W, H, 0, 0, OP_OR);
    w_u16(&d, (u32)(huffman | refine << 1 | log_strips << 2 | corner << 4 | turned << 6 | OP_XOR << 7 | (31 & -3) << 10));
    if (huffman) w_u16(&d, custom ? 3 : 0); /* B.6, B.8, B.11, B.14, B.1 */
    if (refine) k_buf_append(&d, at, 4);
    w_u32(&d, NSTAMP);
    struct { IntCtx dt, fs, ds, it, ri, rdw, rdh, rdx, rdy; } *cx = k_alloc(sizeof(*cx));
    MqCtx id[16] = {0}, *gr = k_alloc(REFINE_CONTEXTS);
    Enc e;
    Out o = {{0}, 0};
    const Huff *dt = huff_standard(&jb, 11), *fs = huff_standard(&jb, 6), *ds = huff_standard(&jb, 8);
    const Huff *rd = huff_standard(&jb, 14), *b_1 = huff_standard(&jb, 1), *ids = NULL;
    static const HuffLine lens[NSYM] = {{0, 2, 0, 0}, {1, 2, 0, 0}, {2, 2, 0, 0}, {3, 3, 0, 0}, {4, 3, 0, 0}};
    static const HuffLine custom_fs[] = {{0, 1, 5, 0}, {-1, 2, 32, 1}, {32, 2, 32, 2}};
    e_start(&e);
    if (huffman) { /* run codes 2 and 3 get one bit each, then the five lengths */
        for (int i = 0; i < 35; i++) w_bits(&o, i == 2 || i == 3, 4);
        for (int i = 0; i < NSYM; i++) w_bits(&o, lens[i].prefix == 3, 1);
        w_align(&o);
        ids = huff_new(&jb, lens, NSYM);
        if (custom) fs = huff_new(&jb, custom_fs, 3);
    }
#define VALUE(table, ctx, v) (huffman ? h_value(&o, table, v) : e_int(&e, &cx->ctx, v))
    int strips = 1 << log_strips, strip = -4, first = 0;
    VALUE(dt, dt, 1); /* the initial position is minus this times four */
    for (int k = 0; k < NSTAMP;) {
        int row = stamps[k].y / strips * strips, pen = 0;
        VALUE(dt, dt, (row - strip) / strips);
        strip = row;
        for (int n = 0; k < NSTAMP && stamps[k].y / strips * strips == row; n++, k++) {
            const Stamp *q = &stamps[k];
            Bm *b = sym[q->id], *base = b;
            int again = refine && q->refine;
            if (again) b = drawing(b->w + 2, b->h - 1);
            int adv = turned ? b->h - 1 : b->w - 1;
            int before = turned ? corner == BOTTOM_LEFT || corner == BOTTOM_RIGHT : corner == TOP_RIGHT || corner == BOTTOM_RIGHT;
            if (!n) VALUE(fs, fs, q->x - first), first = pen = q->x;
            else VALUE(ds, ds, q->x - pen + 3), pen = q->x;
            if (huffman) w_bits(&o, (u32)(q->y - row), log_strips);
            else e_int(&e, &cx->it, q->y - row);
            if (huffman) h_value(&o, ids, q->id);
            else e_id(&e, id, (u32)q->id, 3);
            if (refine) {
                if (huffman) w_bits(&o, (u32)again, 1);
                else e_int(&e, &cx->ri, again);
            }
            if (again) {
                VALUE(rd, rdw, 2), VALUE(rd, rdh, -1), VALUE(rd, rdx, 1), VALUE(rd, rdy, -1);
                if (huffman) {
                    Enc part;
                    e_start(&part);
                    e_refine(&part, gr, b, base, 1 + 1, -1 - 1, 0, 0, at);
                    e_end(&part, 1);
                    h_value(&o, b_1, (i64)part.b.len - 1);
                    w_align(&o);
                    k_buf_append(&o.b, part.b.data + 1, part.b.len - 1);
                    k_buf_free(&part.b);
                } else e_refine(&e, gr, b, base, 1 + 1, -1 - 1, 0, 0, at);
            }
            if (before) pen += adv;
            int x = turned ? q->y : pen, y = turned ? pen : q->y;
            if (corner == TOP_RIGHT || corner == BOTTOM_RIGHT) x -= b->w - 1;
            if (corner == BOTTOM_LEFT || corner == BOTTOM_RIGHT) y -= b->h - 1;
            bm_compose(want, b, x, y, OP_XOR);
            if (!before) pen += adv;
        }
        VALUE(ds, ds, JB_OOB);
    }
#undef VALUE
    if (huffman) k_buf_append(&d, o.b.data, o.b.len), k_buf_free(&e.b);
    else add_run(&d, &e);
    u32 refs[2] = {1, table_ref};
    segment(f, 9, SEG_TEXT + 2, refs, 1 + custom, &d);
    k_buf_free(&o.b), k_buf_free(&d), k_buf_free(&runs), k_free(cx), k_free(gr);
    return want;
}

static void test_symbols(void) {
    Bm *sym[NSYM];
    char name[64];
    for (int i = 0; i < NSYM; i++) sym[i] = glyph(i);
    for (int i = 0; i < 48; i++) {
        int huffman = i & 1, corner = i >> 1 & 3, turned = i >> 3 & 1, refine = i >> 4 & 1, extra = i >> 5;
        int custom = huffman && extra;
        KBuf f = {0};
        page(&f, turned ? 80 : 100, turned ? 100 : 80, 0, 0);
        symbol_segment(&f, 1, sym, huffman, extra);
        if (custom) { /* low 0, high 32: one line of 5 bits; then the open ranges */
            KBuf d = {0};
            Out o = {{0}, 0};
            k_buf_byte(&d, 0 | 1 << 1 | 2 << 4), w_u32(&d, 0), w_u32(&d, 32);
            w_bits(&o, 1, 2), w_bits(&o, 5, 3), w_bits(&o, 2, 2), w_bits(&o, 2, 2);
            k_buf_append(&d, o.b.data, o.b.len);
            segment(&f, 2, SEG_TABLE, NULL, 0, &d);
            k_buf_free(&d), k_buf_free(&o.b);
        }
        Bm *want = text_segment(&f, sym, huffman, corner, turned, refine, custom, 2);
        snprintf(name, sizeof(name), "text case %d", i);
        expect(name, &f, want);
    }
    for (int n = 1; n <= 15; n++) { /* the standard tables are complete and without gaps */
        const Huff *h = huff_standard(&jb, n);
        double sum = 0;
        int count = standard[n - 1].n;
        for (int i = 0; i < count; i++) {
            const HuffLine *l = &h->line[i];
            sum += pow(2, -(double)l->prefix);
            if (i + 1 < count && l[0].kind == 0 && l[1].kind != 1 && l[1].kind != 3) CHECK(l[0].low + (1 << l[0].range) == l[1].low);
        }
        CHECK(sum == 1);
    }
}

/* A second dictionary whose symbols refine or combine those of the first. */
static void test_aggregates(void) {
    static const signed char at[4] = {-1, -1, -1, -1};
    Bm *sym[NSYM + 2];
    for (int i = 0; i < NSYM; i++) sym[i] = glyph(i);
    for (int huffman = 0; huffman < 2; huffman++) {
        KBuf f = {0}, d = {0};
        u32 refs[2] = {1, 2};
        sym[NSYM] = drawing(sym[1]->w + 1, 14); /* a refinement of symbol 1 */
        sym[NSYM + 1] = bm_new(&jb, 30, 14);    /* symbols 0 and 2 side by side */
        bm_compose(sym[NSYM + 1], sym[0], 1, 2, OP_OR);
        bm_compose(sym[NSYM + 1], sym[2], 12, 3, OP_OR);
        page(&f, 60, 20, 0, 0);
        symbol_segment(&f, 1, sym, 0, 0);
        w_u16(&d, (u32)(huffman | 2 | 1 << 10));
        if (!huffman) k_buf_append(&d, usual_at[1], 2);
        k_buf_append(&d, at, 4);
        w_u32(&d, 2), w_u32(&d, 2);
        struct { IntCtx dh, dw, ai, ex, dt, fs, ds, ri, rdx, rdy; } *cx = k_alloc(sizeof(*cx));
        MqCtx id[16] = {0}, *gr = k_alloc(REFINE_CONTEXTS);
        Enc e;
        Out o = {{0}, 0};
        const Huff *t[16];
        for (int i = 1; i < 16; i++) t[i] = huff_standard(&jb, i);
        e_start(&e);
#define VALUE(table, ctx, v) (huffman ? h_value(&o, t[table], v) : e_int(&e, &cx->ctx, v))
#define ID(v) (huffman ? w_bits(&o, v, 3) : e_id(&e, id, v, 3))
        VALUE(4, dh, 14), VALUE(2, dw, sym[NSYM]->w), VALUE(1, ai, 1);
        ID(1);
        VALUE(15, rdx, 2), VALUE(15, rdy, -1);
        if (huffman) {
            Enc part;
            e_start(&part);
            e_refine(&part, gr, sym[NSYM], sym[1], 2, -1, 0, 0, at);
            e_end(&part, 1);
            h_value(&o, t[1], (i64)part.b.len - 1);
            w_align(&o);
            k_buf_append(&o.b, part.b.data + 1, part.b.len - 1);
            k_buf_free(&part.b);
        } else e_refine(&e, gr, sym[NSYM], sym[1], 2, -1, 0, 0, at);
        VALUE(2, dw, 30 - sym[NSYM]->w), VALUE(1, ai, 2);
        VALUE(11, dt, 1), VALUE(11, dt, 3); /* rows: -1, then 2 */
        VALUE(6, fs, 1);
        ID(0);
        if (huffman) w_bits(&o, 0, 1);
        else e_int(&e, &cx->ri, 0);
        VALUE(8, ds, JB_OOB), VALUE(11, dt, 1); /* then 3 */
        VALUE(6, fs, 11);
        ID(2);
        if (huffman) w_bits(&o, 0, 1);
        else e_int(&e, &cx->ri, 0);
        VALUE(8, ds, JB_OOB), VALUE(2, dw, JB_OOB);
        VALUE(1, ex, NSYM), VALUE(1, ex, 2);
#undef VALUE
#undef ID
        if (huffman) k_buf_append(&d, o.b.data, o.b.len), k_buf_free(&e.b);
        else add_run(&d, &e);
        segment(&f, 2, SEG_SYMBOLS, refs, 1, &d);

        /* Show both with a small text region. */
        KBuf q = {0};
        struct { IntCtx dt, fs, ds; } *tx = k_alloc(sizeof(*tx));
        MqCtx tid[4] = {0};
        region(&q, 60, 20, 0, 0, OP_OR);
        w_u16(&q, TOP_LEFT << 4), w_u32(&q, 2);
        e_start(&e);
        e_int(&e, &tx->dt, 0), e_int(&e, &tx->dt, 3), e_int(&e, &tx->fs, 2), e_id(&e, tid, 0, 1);
        e_int(&e, &tx->ds, 5), e_id(&e, tid, 1, 1), e_int(&e, &tx->ds, JB_OOB);
        add_run(&q, &e);
        segment(&f, 3, SEG_TEXT + 2, refs + 1, 1, &q);
        Bm *want = bm_new(&jb, 60, 20);
        bm_compose(want, sym[NSYM], 2, 3, OP_OR);
        bm_compose(want, sym[NSYM + 1], 2 + sym[NSYM]->w - 1 + 5, 3, OP_OR);
        expect(huffman ? "aggregate symbols, Huffman" : "aggregate symbols", &f, want);
        k_buf_free(&d), k_buf_free(&q), k_buf_free(&o.b), k_free(cx), k_free(gr), k_free(tx);
    }
}

static void test_halftone(void) {
    enum { PATS = 9, PW = 6, PH = 5, GW = 13, GH = 11 };
    for (int i = 0; i < 12; i++) {
        int mmr = i & 1, template = i >> 1 & 3, skip = i >= 8 && !mmr;
        Bm *pat[PATS], *all = bm_new(&jb, PATS * PW, PH), *want = bm_new(&jb, 64, 52), *plane[4];
        KBuf f = {0}, d = {0};
        for (int k = 0; k < PATS; k++) {
            pat[k] = bm_new(&jb, PW, PH);
            for (int n = 0; n < PW * PH; n++) put(pat[k], n % PW, n / PW, (n * 7 + k) % PATS < k);
            bm_compose(all, pat[k], k * PW, 0, OP_OR);
        }
        page(&f, 64, 52, 0, 0);
        k_buf_byte(&d, (u8)(mmr | template << 1)), k_buf_byte(&d, PW), k_buf_byte(&d, PH), w_u32(&d, PATS - 1);
        MqCtx *cx = k_alloc(GENERIC_CONTEXTS);
        Enc e;
        signed char at[8] = {-PW, 0, -3, -1, 2, -2, -2, -2};
        if (mmr) {
            KBuf g = fax(all, -1, 0, 0);
            k_buf_append(&d, g.data, g.len), k_buf_free(&g);
        } else {
            e_start(&e);
            e_generic(&e, cx, all, template, 0, at);
            add_run(&d, &e);
        }
        segment(&f, 1, SEG_PATTERNS, NULL, 0, &d);
        d.len = 0;
        /* A slightly turned grid that sticks out on every side. */
        int gx = -900, gy = 700, rx = 1500, ry = 180;
        region(&d, 64, 52, 0, 0, OP_OR);
        k_buf_byte(&d, (u8)(mmr | template << 1 | skip << 3 | OP_XOR << 4));
        w_u32(&d, GW), w_u32(&d, GH), w_u32(&d, (u32)gx), w_u32(&d, (u32)gy), w_u16(&d, (u32)rx), w_u16(&d, (u32)ry);
        for (int k = 0; k < 4; k++) plane[k] = bm_new(&jb, GW, GH);
        Bm *out = bm_new(&jb, GW, GH);
        for (int m = 0; m < GH; m++)
            for (int n = 0; n < GW; n++) {
                int g = (m * 3 + n) % PATS, x = (gx + m * ry + n * rx) >> 8, y = (gy + m * rx - n * ry) >> 8;
                int hidden = x + PW <= 0 || x >= 64 || y + PH <= 0 || y >= 52;
                if (hidden && skip) g = 0, put(out, n, m, 1);
                for (int k = 0; k < 4; k++) put(plane[k], n, m, (g ^ g >> 1) >> k & 1);
                bm_compose(want, pat[g], x, y, OP_XOR);
            }
        if (mmr) {
            for (int k = 3; k >= 0; k--) {
                KBuf g = fax(plane[k], -1, 0, 0);
                k_buf_append(&d, g.data, g.len), k_buf_free(&g);
            }
        } else if (!skip) {
            memset(cx, 0, GENERIC_CONTEXTS);
            e_start(&e);
            for (int k = 3; k >= 0; k--) e_generic(&e, cx, plane[k], template, 0, usual_at[template]);
            add_run(&d, &e);
        } else { /* like e_generic, but silent about the hidden cells */
            memset(cx, 0, GENERIC_CONTEXTS);
            e_start(&e);
            for (int k = 3; k >= 0; k--)
                for (int p = 0; p < GW * GH; p++) {
                    int x = p % GW, y = p / GW;
                    u32 c = 0;
                    if (bm_get(out, x, y)) continue;
                    for (int b = 0; b < near_count[template]; b++) {
                        int dx = near_pixels[template][b][0], dy = near_pixels[template][b][1];
                        if (dx == 99) dx = usual_at[template][dy * 2], dy = usual_at[template][dy * 2 + 1];
                        c |= (u32)bm_get(plane[k], x + dx, y + dy) << b;
                    }
                    e_bit(&e, &cx[c], bm_get(plane[k], x, y));
                }
            add_run(&d, &e);
        }
        u32 refs[1] = {1};
        segment(&f, 2, SEG_HALFTONE + 2, refs, 1, &d);
        char name[64];
        snprintf(name, sizeof(name), "halftone case %d", i);
        expect(name, &f, want);
        k_buf_free(&d), k_free(cx);
    }
}

/* ---- JPEG 2000 encoder --------------------------------------------------- */

typedef struct Cfg {
    const char *name;
    int w, h, ncomp, depth;    /* the area is w x h from (ox, oy) */
    int ox, oy, tw, th, tox, toy; /* tw = 0: a single tile */
    int levels, xcb, ycb, style, lossy, mct, order, layers, ppx, ppy;
    int sub;       /* components 1 and 2 at half size */
    int sop, eph;
    int apart;     /* packet headers: 1 in PPT, 2 in PPM */
    int parts;     /* tile-parts */
    int roi, poc, derived;
    int other;     /* component 1 has its own markers */
    int late;      /* the right COD is in the tiles */
} Cfg;

typedef struct Stuffed { KBuf b; int free; } Stuffed; /* with a zero stuffed after FF */
static void s_bit(Stuffed *o, int v) {
    if (!o->free) {
        o->free = o->b.len && o->b.data[o->b.len - 1] == 0xFF ? 7 : 8;
        k_buf_byte(&o->b, 0);
    }
    o->free--;
    if (v) o->b.data[o->b.len - 1] |= (u8)(1 << o->free);
}
static void s_bits(Stuffed *o, u32 v, int n) {
    while (n--) s_bit(o, v >> n & 1);
}

typedef struct T1 { /* one code-block being coded */
    int w, h, causal, raw, plane;
    const i32 *v; /* signed values */
    u8 sig[4096], visited[4096], refined[4096];
    MqCtx cx[19];
    Enc e;
    Stuffed r;
} T1;

static int t1_sig(const T1 *t, int x, int y, int from) {
    if (x < 0 || y < 0 || x >= t->w || y >= t->h || (t->causal && y >> 2 > from >> 2)) return 0;
    return t->sig[y * t->w + x];
}
static int t1_vote(const T1 *t, int x, int y, int from) {
    return !t1_sig(t, x, y, from) ? 0 : t->v[y * t->w + x] < 0 ? -1 : 1;
}
static void t1_put(T1 *t, int cx, int bit) {
    if (t->raw) s_bit(&t->r, bit);
    else e_bit(&t->e, &t->cx[cx], bit);
}
static int t1_around(const T1 *t, int x, int y, int band) { /* table D.1 */
    int h = t1_sig(t, x - 1, y, y) + t1_sig(t, x + 1, y, y), v = t1_sig(t, x, y - 1, y) + t1_sig(t, x, y + 1, y);
    int d = t1_sig(t, x - 1, y - 1, y) + t1_sig(t, x + 1, y - 1, y) + t1_sig(t, x - 1, y + 1, y) + t1_sig(t, x + 1, y + 1, y);
    if (band == 3) return d >= 3 ? 8 : d == 2 ? 6 + (h + v > 0) : d == 1 ? 3 + K_MIN(h + v, 2) : K_MIN(h + v, 2);
    if (band == 1) { int s = h; h = v, v = s; }
    return h == 2 ? 8 : h == 1 ? (v ? 7 : d ? 6 : 5) : v ? v + 2 : K_MIN(d, 2);
}
static void t1_sign(T1 *t, int x, int y) { /* table D.3 */
    static const int ctx[3][3] = {{13, 12, 11}, {10, 9, 10}, {11, 12, 13}}, flip[3][3] = {{1, 1, 1}, {1, 0, 0}, {0, 0, 0}};
    int h = t1_vote(t, x - 1, y, y) + t1_vote(t, x + 1, y, y), v = t1_vote(t, x, y - 1, y) + t1_vote(t, x, y + 1, y);
    int s = t->v[y * t->w + x] < 0;
    h = K_CLAMP(h, -1, 1) + 1, v = K_CLAMP(v, -1, 1) + 1;
    t1_put(t, ctx[h][v], t->raw ? s : s ^ flip[h][v]);
    t->sig[y * t->w + x] = 1;
}
static int t1_digit(const T1 *t, int x, int y) { return abs(t->v[y * t->w + x]) >> t->plane & 1; }

static void t1_pass(T1 *t, int kind, int band) {
    for (int s = 0; s < t->h; s += 4)
        for (int x = 0; x < t->w; x++)
            for (int y = s; y < K_MIN(s + 4, t->h); y++) {
                int i = y * t->w + x, ctx = t1_around(t, x, y, band);
                if (kind == 0) {
                    if (t->sig[i] || !ctx) continue;
                    t->visited[i] = 1;
                    t1_put(t, ctx, t1_digit(t, x, y));
                    if (t1_digit(t, x, y)) t1_sign(t, x, y);
                } else if (kind == 1) {
                    if (!t->sig[i] || t->visited[i]) continue;
                    t1_put(t, t->refined[i] ? 16 : ctx ? 15 : 14, t1_digit(t, x, y));
                    t->refined[i] = 1;
                } else {
                    if (y == s && s + 4 <= t->h) {
                        int quiet = 1, run = 0;
                        for (int k = 0; k < 4; k++)
                            quiet &= !t->sig[i + k * t->w] && !t->visited[i + k * t->w] && !t1_around(t, x, y + k, band);
                        if (quiet) {
                            while (run < 4 && !t1_digit(t, x, y + run)) run++;
                            t1_put(t, 17, run < 4);
                            if (run == 4) break;
                            t1_put(t, 18, run >> 1), t1_put(t, 18, run & 1);
                            y += run;
                            t1_sign(t, x, y);
                            continue;
                        }
                    }
                    if (t->sig[i] || t->visited[i]) continue;
                    t1_put(t, ctx, t1_digit(t, x, y));
                    if (t1_digit(t, x, y)) t1_sign(t, x, y);
                }
            }
}

typedef struct EBlock {
    KBuf d;
    int zero, total, nseg, passes[100], len[100], sent[100], lblock, done;
} EBlock;

static void t1_reset(T1 *t) {
    memset(t->cx, 0, sizeof(t->cx));
    t->cx[0] = 8, t->cx[17] = 6, t->cx[18] = 92;
}

static void t1_block(EBlock *b, const i32 *v, int w, int h, int planes, int band, int style) {
    T1 *t = k_alloc(sizeof(*t));
    int top = 0, open = 0;
    t->w = w, t->h = h, t->v = v, t->causal = !!(style & STYLE_CAUSAL);
    for (int i = 0; i < w * h; i++)
        while (abs(v[i]) >> top) top++;
    CHECK(top <= planes);
    b->zero = planes - top, b->total = top ? 3 * top - 2 : 0, b->lblock = 3;
    t1_reset(t);
    for (int p = 0; p < b->total; p++) {
        int kind = (p + 2) % 3, lazy = style & STYLE_BYPASS, end = p + 1 == b->total || style & STYLE_TERMINATE;
        if (lazy && p >= 9 && kind != 0) end = 1; /* before and after each raw pair */
        t->plane = top - 1 - (p + 2) / 3;
        if (!open) {
            t->raw = lazy && p >= 10 && kind != 2;
            if (!t->raw) e_start(&t->e);
            t->r.free = 0;
        }
        open++;
        t1_pass(t, kind, band);
        if (kind == 2) {
            memset(t->visited, 0, sizeof(t->visited));
            for (int k = 3; k >= 0 && style & STYLE_SEGMENTATION; k--) t1_put(t, 18, 10 >> k & 1);
        }
        if (style & STYLE_RESET) t1_reset(t);
        if (!end) continue;
        if (!t->raw) e_end(&t->e, 0);
        KBuf *from = t->raw ? &t->r.b : &t->e.b;
        size_t skip = !t->raw;
        b->passes[b->nseg] = open, b->len[b->nseg++] = (int)(from->len - skip);
        k_buf_append(&b->d, from->data + skip, from->len - skip);
        k_buf_free(from);
        open = 0;
    }
    k_free(t);
}

/* Tag trees, coded as B.10.2 describes them. */
typedef struct ETree { int w[16], h[16], n, *val[16], *low[16], *known[16]; } ETree;
static void tree_init(ETree *t, KArena *a, int w, int h, const int *leaf) {
    for (t->n = 0;; w = (w + 1) / 2, h = (h + 1) / 2) {
        int k = t->n++, size = w * h;
        t->w[k] = w, t->h[k] = h;
        t->val[k] = k_arena_alloc(a, (size_t)size * 4 + 4);
        t->low[k] = k_arena_alloc(a, (size_t)size * 4 + 4), t->known[k] = k_arena_alloc(a, (size_t)size * 4 + 4);
        for (int i = 0; i < size; i++) t->val[k][i] = k ? 9999 : leaf[i];
        for (int i = 0; k && i < t->w[k - 1] * t->h[k - 1]; i++) {
            int *up = &t->val[k][i / t->w[k - 1] / 2 * w + i % t->w[k - 1] / 2];
            *up = K_MIN(*up, t->val[k - 1][i]);
        }
        if (size <= 1) return;
    }
}
static void tree_put(ETree *t, Stuffed *o, int leaf, int limit) {
    int x = leaf % t->w[0], y = leaf / t->w[0], low = 0;
    for (int k = t->n - 1; k >= 0; k--) {
        int i = (y >> k) * t->w[k] + (x >> k);
        low = K_MAX(low, t->low[k][i]);
        for (; low < limit && low < t->val[k][i]; low++) s_bit(o, 0);
        if (low < limit && !t->known[k][i]) s_bit(o, 1), t->known[k][i] = 1;
        t->low[k][i] = low;
    }
}

typedef struct EBand { int kind, x0, y0, x1, y1, planes; i32 *v; } EBand;
typedef struct EPrec { int across[3], down[3], sent; EBlock *b[3]; ETree in[3], zero[3]; } EPrec;
typedef struct ERes { int x0, y0, x1, y1, across, down, count, nbands, ppx, ppy; EBand band[3]; EPrec *p; } ERes;
typedef struct EPacket { KBuf head, body; } EPacket;
typedef struct ETile {
    const Cfg *c;
    KArena a;
    int x0, y0, x1, y1;
    ERes res[4][8];
    EPacket *packet;
    int npacket;
} ETile;

static int up(int a, int b) { return (a + b - 1) / b; }
static int up2(int a, int s) { return (a + (1 << s) - 1) >> s; }
static int comp_dx(const Cfg *c, int i) { return c->sub && (i == 1 || i == 2) ? 2 : 1; }
static int comp_levels(const Cfg *c, int i) { return c->other && i == 1 ? c->levels - 1 : c->levels; }

/* What the picture is, before any coding. */
static int sample(const Cfg *c, int i, int x, int y) {
    double v = 128 + 90 * sin(x * 0.11 + i) * cos(y * 0.07 - i) + (x * 7919 + y * 104729 + i * 31) % 13 - 6;
    if ((x / 16 + y / 16) % 3 == i) v += 60;
    int n = (int)(v * (double)(1 << c->depth) / 256);
    return K_CLAMP(n, 0, (1 << c->depth) - 1);
}

static int mirrored(int i, int a, int b) {
    while (i < a || i >= b) i = i < a ? 2 * a - i : 2 * (b - 1) - i;
    return i;
}
static void forward(double *s, int a, int b, int lossy) { /* s[0] is position a */
    static const double k[4] = {-1.586134342059924, -0.052980118572961, 0.882911075530934, 0.443506852043971};
    if (b - a == 1) {
        if (a & 1) s[0] *= 2;
        return;
    }
    for (int step = 0; step < (lossy ? 4 : 2); step++)
        for (int i = a; i < b; i++) {
            if ((i & 1) == (step & 1)) continue;
            double sum = s[mirrored(i - 1, a, b) - a] + s[mirrored(i + 1, a, b) - a];
            s[i - a] += lossy ? k[step] * sum : step ? floor((sum + 2) / 4) : -floor(sum / 2);
        }
    for (int i = a; lossy && i < b; i++) s[i - a] *= i & 1 ? 1.230174104914001 : 1 / 1.230174104914001;
}

#define ROI_SHIFT 14
static int band_exponent(const Cfg *c, int kind, int r) {
    int gain = kind == 0 ? 0 : kind == 3 ? 2 : 1;
    if (!c->lossy) return c->depth + gain + 1;
    return c->derived ? c->depth + 4 - (r ? r - 1 : 0) : c->depth + gain + 3;
}

static void e_component(ETile *t, int i, double *s, int w) {
    const Cfg *c = t->c;
    int dx = comp_dx(c, i), nl = comp_levels(c, i);
    int x0 = up(t->x0, dx), y0 = up(t->y0, dx), x1 = up(t->x1, dx), y1 = up(t->y1, dx);
    double *line = k_alloc(4096 * sizeof(double));
    for (int r = nl; r >= 0; r--) {
        ERes *q = &t->res[i][r];
        q->x0 = x0, q->y0 = y0, q->x1 = x1, q->y1 = y1;
        q->ppx = c->ppx ? c->ppx : 15, q->ppy = c->ppy ? c->ppy : 15;
        if (r) {
            for (int x = x0; x < x1; x++) {
                for (int y = y0; y < y1; y++) line[y - y0] = s[(y - y0) * w + x - x0];
                forward(line, y0, y1, c->lossy);
                for (int y = y0; y < y1; y++) s[(y - y0) * w + x - x0] = line[y - y0];
            }
            for (int y = y0; y < y1; y++) forward(s + (y - y0) * w, x0, x1, c->lossy);
        }
        q->nbands = r ? 3 : 1;
        for (int k = 0; k < q->nbands; k++) {
            EBand *b = &q->band[k];
            b->kind = r ? k + 1 : 0;
            int hx = b->kind & 1, hy = b->kind >> 1, e = band_exponent(c, b->kind, r), m = c->lossy ? 300 : 0;
            int gain = b->kind == 0 ? 0 : b->kind == 3 ? 2 : 1, step = r ? 2 : 1;
            double delta = c->lossy ? pow(2, c->depth + gain - e) * (1 + m / 2048.0) : 1;
            b->planes = 2 + e - 1 + (c->roi ? ROI_SHIFT : 0);
            b->x0 = r ? (x0 + !hx) >> 1 : x0, b->x1 = r ? (x1 + !hx) >> 1 : x1;
            b->y0 = r ? (y0 + !hy) >> 1 : y0, b->y1 = r ? (y1 + !hy) >> 1 : y1;
            int bw = b->x1 - b->x0;
            b->v = k_arena_alloc(&t->a, (size_t)K_MAX(bw * (b->y1 - b->y0), 1) * 4);
            for (int y = b->y0; y < b->y1; y++)
                for (int x = b->x0; x < b->x1; x++) {
                    double d = s[(y * step + (r ? hy : 0) - y0) * w + x * step + (r ? hx : 0) - x0];
                    int v = (int)(fabs(d) / delta);
                    if (c->roi && (x + y) % 5 < 2) v <<= ROI_SHIFT;
                    b->v[(y - b->y0) * bw + x - b->x0] = d < 0 ? -v : v;
                }
        }
        if (r) { /* what is left for the next level */
            for (int y = (y0 + 1) / 2; y < (y1 + 1) / 2; y++)
                for (int x = (x0 + 1) / 2; x < (x1 + 1) / 2; x++)
                    s[(y - (y0 + 1) / 2) * w + x - (x0 + 1) / 2] = s[(2 * y - y0) * w + 2 * x - x0];
            x0 = (x0 + 1) / 2, x1 = (x1 + 1) / 2, y0 = (y0 + 1) / 2, y1 = (y1 + 1) / 2;
        }
        int px0 = q->x0 >> q->ppx, py0 = q->y0 >> q->ppy;
        q->across = q->x1 > q->x0 ? up2(q->x1, q->ppx) - px0 : 0;
        q->down = q->y1 > q->y0 ? up2(q->y1, q->ppy) - py0 : 0;
        q->p = k_arena_alloc(&t->a, (size_t)(q->across * q->down + 1) * sizeof(EPrec));
        for (int n = 0; n < q->across * q->down; n++)
            for (int k = 0; k < q->nbands; k++) {
                const EBand *b = &q->band[k];
                EPrec *p = &q->p[n];
                int sx = q->ppx - (r > 0), sy = q->ppy - (r > 0), px = px0 + n % q->across, py = py0 + n / q->across;
                int u0 = K_MAX(b->x0, px << sx), u1 = K_MIN(b->x1, (px + 1) << sx);
                int v0 = K_MAX(b->y0, py << sy), v1 = K_MIN(b->y1, (py + 1) << sy);
                int xcb = K_MIN(c->xcb, sx), ycb = K_MIN(c->ycb, sy);
                if (u0 >= u1 || v0 >= v1) continue;
                int bx = u0 >> xcb, by = v0 >> ycb, nx = up2(u1, xcb) - bx, ny = up2(v1, ycb) - by;
                p->across[k] = nx, p->down[k] = ny;
                p->b[k] = k_arena_alloc(&t->a, (size_t)(nx * ny) * sizeof(EBlock));
                int *first = k_arena_alloc(&t->a, (size_t)(nx * ny) * 4), *zero = k_arena_alloc(&t->a, (size_t)(nx * ny) * 4);
                for (int g = 0; g < nx * ny; g++) {
                    int a0 = K_MAX(u0, (bx + g % nx) << xcb), a1 = K_MIN(u1, (bx + g % nx + 1) << xcb);
                    int b0 = K_MAX(v0, (by + g / nx) << ycb), b1 = K_MIN(v1, (by + g / nx + 1) << ycb), area = 0;
                    i32 *copy = k_alloc((size_t)((a1 - a0) * (b1 - b0)) * 4);
                    for (int y = b0; y < b1; y++)
                        for (int x = a0; x < a1; x++) copy[area++] = b->v[(y - b->y0) * (b->x1 - b->x0) + x - b->x0];
                    EBlock *o = &p->b[k][g];
                    t1_block(o, copy, a1 - a0, b1 - b0, b->planes, b->kind, c->style);
                    k_free(copy);
                    zero[g] = o->zero;
                    while (first[g] < c->layers && !(o->total * (first[g] + 1) / c->layers)) first[g]++;
                }
                tree_init(&p->in[k], &t->a, nx, ny, first);
                tree_init(&p->zero[k], &t->a, nx, ny, zero);
            }
    }
    k_free(line);
}

static int log2_of(int v) {
    int n = 0;
    while (v >> (n + 1)) n++;
    return n;
}

static void e_packet(ETile *t, int i, int r, int k, int layer) {
    const Cfg *c = t->c;
    ERes *q = &t->res[i][r];
    EPrec *p = &q->p[k];
    if (p->sent > layer) return;
    p->sent++;
    t->packet = k_realloc(t->packet, (size_t)(t->npacket + 1) * sizeof(EPacket));
    EPacket *o = &t->packet[t->npacket++];
    memset(o, 0, sizeof(*o));
    if (c->sop) w_u32(&o->body, 0xFF910004), w_u16(&o->body, (u32)(t->npacket - 1));
    Stuffed h = {{0}, 0};
    int empty = 1;
    for (int b = 0; b < q->nbands; b++)
        for (int g = 0; g < p->across[b] * p->down[b]; g++) empty &= p->b[b][g].total * (layer + 1) / c->layers <= p->b[b][g].done;
    s_bit(&h, !empty);
    for (int b = 0; b < q->nbands && !empty; b++)
        for (int g = 0; g < p->across[b] * p->down[b]; g++) {
            EBlock *e = &p->b[b][g];
            int from = e->done, to = e->total * (layer + 1) / c->layers, n = to - from, at = 0, grow = 0;
            if (from) s_bit(&h, n > 0);
            else tree_put(&p->in[b], &h, g, layer + 1);
            if (!n) continue;
            if (!from) tree_put(&p->zero[b], &h, g, e->zero + 1);
            if (n == 1) s_bits(&h, 0, 1);
            else if (n == 2) s_bits(&h, 2, 2);
            else if (n < 6) s_bits(&h, (u32)(12 | (n - 3)), 4);
            else if (n < 37) s_bits(&h, (u32)(0x1E0 | (n - 6)), 9);
            else s_bits(&h, (u32)(0xFF80 | (n - 37)), 16);
            int len[100] = {0}, take[100] = {0}, offset = 0;
            for (int s = 0; s < e->nseg; at += e->passes[s++]) {
                take[s] = K_MIN(to, at + e->passes[s]) - K_MAX(from, at);
                if (take[s] <= 0) continue;
                int want = to >= at + e->passes[s] ? e->len[s] : e->len[s] * (to - at) / e->passes[s];
                len[s] = want - e->sent[s];
                while (len[s] >> (e->lblock + grow + log2_of(take[s]))) grow++;
            }
            for (int s = 0; s < grow; s++) s_bit(&h, 1);
            s_bit(&h, 0);
            e->lblock += grow;
            for (int s = 0; s < e->nseg; offset += e->len[s++]) {
                if (take[s] <= 0) continue;
                s_bits(&h, (u32)len[s], e->lblock + log2_of(take[s]));
                k_buf_append(&o->body, e->d.data + offset + e->sent[s], (size_t)len[s]);
                e->sent[s] += len[s];
            }
            e->done = to;
        }
    if (h.b.data[h.b.len - 1] == 0xFF) k_buf_byte(&h.b, 0);
    if (c->eph) w_u16(&h.b, 0xFF92);
    o->head = h.b;
}

/* The five orders as B.12.1 writes them, point by point. */
static void e_order(ETile *t, int order, int r0, int r1) {
    const Cfg *c = t->c;
    int most = c->levels + 1;
    r1 = K_MIN(r1, most);
    if (order < 2) {
        for (int a = order ? r0 : 0; a < (order ? r1 : c->layers); a++)
            for (int b = order ? 0 : r0; b < (order ? c->layers : r1); b++)
                for (int i = 0; i < c->ncomp; i++) {
                    int r = order ? a : b, l = order ? b : a;
                    if (r > comp_levels(c, i)) continue;
                    for (int k = 0; k < t->res[i][r].across * t->res[i][r].down; k++) e_packet(t, i, r, k, l);
                }
        return;
    }
    for (int i = 0; i < c->ncomp; i++)
        for (int r = 0; r < most; r++) t->res[i][r].count = 0;
    int outer = order == 2 ? r1 : order == 4 ? c->ncomp : 1;
    for (int o = order == 2 ? r0 : 0; o < outer; o++)
        for (int y = t->y0; y < t->y1; y++)
            for (int x = t->x0; x < t->x1; x++)
                for (int i = order == 4 ? o : 0; i < (order == 4 ? o + 1 : c->ncomp); i++)
                    for (int r = order == 2 ? o : r0; r < (order == 2 ? o + 1 : r1); r++) {
                        ERes *q = &t->res[i][r];
                        int down = comp_levels(c, i) - r, d = comp_dx(c, i);
                        if (down < 0 || q->count >= q->across * q->down) continue;
                        i64 sx = (i64)d << (q->ppx + down), sy = (i64)d << (q->ppy + down);
                        if (y % sy && !(y == t->y0 && q->y0 % (1 << q->ppy))) continue;
                        if (x % sx && !(x == t->x0 && q->x0 % (1 << q->ppx))) continue;
                        for (int l = 0; l < c->layers; l++) e_packet(t, i, r, q->count, l);
                        q->count++;
                    }
}

static void e_tile(ETile *t, const Cfg *c) {
    double *s[4];
    int w[4], area = 0;
    for (int i = 0; i < c->ncomp; i++) {
        int d = comp_dx(c, i), x0 = up(t->x0, d), x1 = up(t->x1, d), y0 = up(t->y0, d), y1 = up(t->y1, d);
        w[i] = x1 - x0, area = w[i] * (y1 - y0);
        s[i] = k_alloc((size_t)K_MAX(area, 1) * sizeof(double));
        for (int k = 0; k < area; k++) s[i][k] = sample(c, i, x0 + k % w[i], y0 + k / w[i]) - (1 << (c->depth - 1));
    }
    for (int k = 0; c->mct && k < w[0] * (t->y1 - t->y0); k++) {
        double r = s[0][k], g = s[1][k], b = s[2][k];
        s[0][k] = c->lossy ? 0.299 * r + 0.587 * g + 0.114 * b : floor((r + 2 * g + b) / 4);
        s[1][k] = c->lossy ? -0.168736 * r - 0.331264 * g + 0.5 * b : b - g;
        s[2][k] = c->lossy ? 0.5 * r - 0.418688 * g - 0.081312 * b : r - g;
    }
    for (int i = 0; i < c->ncomp; i++) e_component(t, i, s[i], w[i]), k_free(s[i]);
    if (c->poc) e_order(t, 1, 0, 2), e_order(t, 4, 0, 33);
    else e_order(t, c->order, 0, 33);
}

static void e_coding(KBuf *f, const Cfg *c, int levels) { /* the common end of COD and COC */
    k_buf_byte(f, (u8)levels), k_buf_byte(f, (u8)(c->xcb - 2)), k_buf_byte(f, (u8)(c->ycb - 2));
    k_buf_byte(f, (u8)c->style), k_buf_byte(f, !c->lossy);
    for (int r = 0; c->ppx && r <= levels; r++) k_buf_byte(f, (u8)(c->ppy << 4 | c->ppx));
}
static void e_quant(KBuf *f, const Cfg *c, int levels) {
    k_buf_byte(f, (u8)(2 << 5 | (!c->lossy ? 0 : c->derived ? 1 : 2)));
    for (int i = 0; i < (c->derived ? 1 : 3 * levels + 1); i++) {
        int e = band_exponent(c, i ? (i - 1) % 3 + 1 : 0, i ? (i - 1) / 3 + 1 : 0);
        if (c->lossy) w_u16(f, (u32)(e << 11 | 300));
        else k_buf_byte(f, (u8)(e << 3));
    }
}
static void e_marker(KBuf *f, int marker, KBuf *d) {
    w_u16(f, (u32)marker), w_u16(f, (u32)d->len + 2);
    k_buf_append(f, d->data, d->len);
    d->len = 0;
}
static void e_style(KBuf *f, const Cfg *c, int wrong) {
    KBuf d = {0};
    k_buf_byte(&d, (u8)((c->ppx > 0) | c->sop << 1 | c->eph << 2)), k_buf_byte(&d, (u8)(wrong ? 0 : c->order));
    w_u16(&d, (u32)(wrong ? 1 : c->layers)), k_buf_byte(&d, (u8)c->mct);
    e_coding(&d, c, wrong ? 0 : c->levels);
    e_marker(f, COD, &d);
    e_quant(&d, c, c->levels);
    e_marker(f, QCD, &d);
    k_buf_free(&d);
}

static KBuf jpeg2000(const Cfg *c) {
    KBuf f = {0}, d = {0}, ppm = {0}, body = {0};
    int x1 = c->ox + c->w, y1 = c->oy + c->h, tw = c->tw ? c->tw : x1, th = c->tw ? c->th : y1;
    int across = up(x1 - c->tox, tw), down = up(y1 - c->toy, th), parts = c->parts ? c->parts : 1;
    w_u16(&f, SOC);
    w_u16(&d, 0), w_u32(&d, (u32)x1), w_u32(&d, (u32)y1), w_u32(&d, (u32)c->ox), w_u32(&d, (u32)c->oy);
    w_u32(&d, (u32)tw), w_u32(&d, (u32)th), w_u32(&d, (u32)c->tox), w_u32(&d, (u32)c->toy), w_u16(&d, (u32)c->ncomp);
    for (int i = 0; i < c->ncomp; i++)
        k_buf_byte(&d, (u8)(c->depth - 1)), k_buf_byte(&d, (u8)comp_dx(c, i)), k_buf_byte(&d, (u8)comp_dx(c, i));
    e_marker(&f, SIZ, &d);
    if (c->other) { /* before COD: the order must not matter */
        k_buf_byte(&d, 1), k_buf_byte(&d, !!c->ppx), e_coding(&d, c, c->levels - 1), e_marker(&f, COC, &d);
        k_buf_byte(&d, 1), e_quant(&d, c, c->levels - 1), e_marker(&f, QCC, &d);
    }
    e_style(&f, c, c->late);
    for (int i = 0; c->roi && i < c->ncomp; i++)
        k_buf_byte(&d, (u8)i), k_buf_byte(&d, 0), k_buf_byte(&d, ROI_SHIFT), e_marker(&f, RGN, &d);
    if (c->poc) {
        static const u8 poc[14] = {0, 0, 0, 9, 2, 0, 1, 0, 0, 0, 9, 33, 0, 4};
        k_buf_append(&d, poc, 14), e_marker(&f, POC, &d);
    }
    for (int part = 0; part < parts; part++) /* tile-parts of all the tiles interleaved */
        for (int n = 0; n < across * down; n++) {
            ETile *t = k_alloc(sizeof(*t));
            int x = c->tox + n % across * tw, y = c->toy + n / across * th;
            t->c = c;
            t->x0 = K_MAX(x, c->ox), t->x1 = K_MIN(x + tw, x1), t->y0 = K_MAX(y, c->oy), t->y1 = K_MIN(y + th, y1);
            e_tile(t, c);
            KBuf head = {0}, data = {0}, extra = {0};
            for (int k = 0; k < t->npacket; k++) {
                if (k * parts / t->npacket == part) {
                    k_buf_append(c->apart ? &head : &data, t->packet[k].head.data, t->packet[k].head.len);
                    if (!c->apart) { /* SOP goes first */
                        size_t sop = c->sop ? 6 : 0, hn = t->packet[k].head.len;
                        data.len -= hn;
                        k_buf_append(&data, t->packet[k].body.data, sop);
                        k_buf_append(&data, t->packet[k].head.data, hn);
                        k_buf_append(&data, t->packet[k].body.data + sop, t->packet[k].body.len - sop);
                    } else k_buf_append(&data, t->packet[k].body.data, t->packet[k].body.len);
                }
                k_buf_free(&t->packet[k].head), k_buf_free(&t->packet[k].body);
            }
            if (c->late && !part) e_style(&extra, c, 0);
            if (c->apart == 1) k_buf_byte(&d, 0), k_buf_append(&d, head.data, head.len), e_marker(&extra, PPT, &d);
            if (c->apart == 2) w_u32(&ppm, (u32)head.len), k_buf_append(&ppm, head.data, head.len);
            w_u16(&body, SOT), w_u16(&body, 10), w_u16(&body, (u32)n), w_u32(&body, (u32)(14 + extra.len + data.len));
            k_buf_byte(&body, (u8)part), k_buf_byte(&body, (u8)parts);
            k_buf_append(&body, extra.data, extra.len), w_u16(&body, SOD), k_buf_append(&body, data.data, data.len);
            for (int i = 0; i < c->ncomp; i++)
                for (int r = 0; r <= comp_levels(c, i); r++) {
                    ERes *q = &t->res[i][r];
                    for (int k = 0; k < q->across * q->down * 3; k++) {
                        EPrec *p = &q->p[k / 3];
                        for (int g = 0; g < p->across[k % 3] * p->down[k % 3]; g++) k_buf_free(&p->b[k % 3][g].d);
                    }
                }
            k_buf_free(&head), k_buf_free(&data), k_buf_free(&extra);
            k_free(t->packet), k_arena_free(&t->a), k_free(t);
        }
    for (size_t at = 0, i = 0; at < ppm.len; i++) { /* pieces cut anywhere */
        size_t n = K_MIN(ppm.len - at, (size_t)1001);
        k_buf_byte(&d, (u8)i), k_buf_append(&d, ppm.data + at, n), e_marker(&f, PPM, &d);
        at += n;
    }
    k_buf_append(&f, body.data, body.len);
    w_u16(&f, EOC);
    k_buf_free(&d), k_buf_free(&ppm), k_buf_free(&body);
    return f;
}

static void box(KBuf *f, const char *type, const void *d, size_t n) {
    w_u32(f, (u32)n + 8), k_buf_append(f, type, 4), k_buf_append(f, d, n);
}

static void test_jpx(void) {
    static const Cfg cases[] = {
        {.name = "no transform", .w = 40, .h = 30, .ncomp = 1, .depth = 8,
         .levels = 0, .xcb = 6, .ycb = 6, .layers = 1},
        {.name = "one level", .w = 41, .h = 33, .ncomp = 1, .depth = 8, .levels = 1, .xcb = 6, .ycb = 6, .layers = 1},
        {.name = "small blocks", .w = 150, .h = 97, .ncomp = 1, .depth = 8,
         .levels = 4, .xcb = 3, .ycb = 4, .layers = 1},
        {.name = "RCT", .w = 90, .h = 71, .ncomp = 3, .depth = 8,
         .levels = 3, .xcb = 5, .ycb = 5, .layers = 1, .mct = 1},
        {.name = "ICT", .w = 90, .h = 71, .ncomp = 3, .depth = 8,
         .levels = 3, .xcb = 5, .ycb = 5, .layers = 1, .mct = 1, .lossy = 1},
        {.name = "derived steps", .w = 90, .h = 71, .ncomp = 1, .depth = 8,
         .levels = 3, .xcb = 5, .ycb = 5, .layers = 2, .lossy = 1, .derived = 1},
        {.name = "layers", .w = 120, .h = 80, .ncomp = 1, .depth = 8, .levels = 3, .xcb = 4, .ycb = 4, .layers = 5},
        {.name = "bypass", .w = 100, .h = 60, .ncomp = 1, .depth = 12,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 3, .style = 1},
        {.name = "reset", .w = 100, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 3, .style = 2},
        {.name = "terminate", .w = 100, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 3, .style = 4},
        {.name = "causal", .w = 100, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 1, .style = 8},
        {.name = "segmentation", .w = 100, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 1, .style = 32},
        {.name = "every style", .w = 100, .h = 60, .ncomp = 1, .depth = 12,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 4, .style = 47},
        {.name = "tiles", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .tw = 37, .th = 29,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .mct = 1},
        {.name = "offsets", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7, .tw = 41, .th = 35, .tox = 5, .toy = 3,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 1, .mct = 1},
        {.name = "offsets, 9/7", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7, .tw = 41, .th = 35, .tox = 5, .toy = 3,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 1, .mct = 1, .lossy = 1},
        {.name = "one-pixel tiles", .w = 9, .h = 7, .ncomp = 1, .depth = 8, .ox = 3, .oy = 1, .tw = 4, .th = 3,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 1},
        {.name = "RLCP precincts", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .order = 1, .ppx = 4, .ppy = 5},
        {.name = "RPCL", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .order = 2, .ppx = 4, .ppy = 5, .sub = 1},
        {.name = "PCRL", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .order = 3, .ppx = 4, .ppy = 5, .sub = 1},
        {.name = "CPRL", .w = 100, .h = 77, .ncomp = 3, .depth = 8, .ox = 13, .oy = 7, .tw = 60, .th = 50,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .order = 4, .ppx = 4, .ppy = 5, .sub = 1},
        {.name = "SOP and EPH", .w = 90, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 3, .sop = 1, .eph = 1, .parts = 3},
        {.name = "PPT", .w = 90, .h = 60, .ncomp = 1, .depth = 8, .tw = 50, .th = 60,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 3, .apart = 1, .parts = 2, .eph = 1},
        {.name = "PPM", .w = 90, .h = 60, .ncomp = 1, .depth = 8, .tw = 50, .th = 60,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 3, .apart = 2, .parts = 2, .sop = 1},
        {.name = "region of interest", .w = 90, .h = 60, .ncomp = 1, .depth = 8,
         .levels = 2, .xcb = 5, .ycb = 5, .layers = 2, .roi = 1},
        {.name = "progression changes", .w = 90, .h = 60, .ncomp = 3, .depth = 8,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .poc = 1, .ppx = 5, .ppy = 5},
        {.name = "COC and QCC", .w = 90, .h = 60, .ncomp = 3, .depth = 8,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .other = 1, .order = 2},
        {.name = "COD in the tiles", .w = 90, .h = 60, .ncomp = 1, .depth = 8, .tw = 50, .th = 60,
         .levels = 3, .xcb = 4, .ycb = 4, .layers = 2, .late = 1, .order = 1},
        {.name = "1 bit", .w = 50, .h = 60, .ncomp = 1, .depth = 1, .levels = 2, .xcb = 4, .ycb = 4, .layers = 1},
        {.name = "16 bits", .w = 50, .h = 60, .ncomp = 1, .depth = 16,
         .levels = 2, .xcb = 4, .ycb = 4, .layers = 2, .style = 1},
        {.name = "four components", .w = 50, .h = 60, .ncomp = 4, .depth = 8,
         .levels = 2, .xcb = 10, .ycb = 2, .layers = 1},
    };
    int w, h, n, alpha, space;
    for (int i = 0; i < K_COUNT(cases); i++) {
        const Cfg *c = &cases[i];
        KBuf f = jpeg2000(c);
        u8 *out = codec_jpx_decode(f.data, f.len, &w, &h, &n, &alpha, &space);
        CHECK_CASE(out && w == c->w && h == c->h && n == c->ncomp && !alpha && space == (n == 1 ? 1 : n == 3 ? 2 : 0), c->name);
        int worst = 0;
        for (int k = 0; out && k < w * h * n; k++) {
            int comp = k % n, d = comp_dx(c, comp), x = c->ox + k / n % w, y = c->oy + k / n / w;
            /* The first sample of a half-size component may lie past the first pixel. */
            int cx = K_MAX(x / d, up(c->ox, d)), cy = K_MAX(y / d, up(c->oy, d));
            int want = (int)(sample(c, comp, cx, cy) * 255.0 / ((1 << c->depth) - 1) + 0.5);
            worst = K_MAX(worst, abs(out[k] - want));
        }
        char note[80];
        snprintf(note, sizeof(note), "%s: off by %d", c->name, worst);
        CHECK_CASE(out && worst <= (c->lossy ? 2 : 0), note);
        k_free(out);
        for (int k = 0; k < 60; k++) {
            size_t len = k % 3 ? f.len : rnd() % f.len, from = 2 + 40 + (size_t)c->ncomp * 3; /* not the size itself */
            u8 *copy = malloc(len ? len : 1);
            memcpy(copy, f.data, len);
            /* Half of the damage goes to the headers. */
            for (int q = k % 3 ? 1 + (int)(rnd() % 4) : 0; q > 0 && len > from; q--)
                copy[from + rnd() % (rnd() & 1 ? len - from : K_MIN(len - from, 60))] = (u8)rnd();
            k_free(codec_jpx_decode(copy, len, &w, &h, &n, &alpha, &space));
            free(copy);
        }
        k_buf_free(&f);
    }

    /* The boxes around it: a palette, opacity, and another colour space. */
    static const Cfg one = {.w = 20, .h = 16, .ncomp = 1, .depth = 2, .levels = 1, .xcb = 4, .ycb = 4, .layers = 1};
    static const Cfg four = {.w = 20, .h = 16, .ncomp = 4, .depth = 8, .levels = 1, .xcb = 4, .ycb = 4, .layers = 1};
    static const u8 rgb[7] = {1, 0, 0, 0, 0, 0, 16}, ycc[7] = {1, 0, 0, 0, 0, 0, 18};
    static const u8 pclr[18] = {0, 4, 3, 7, 7, 7, 1, 2, 3, 40, 50, 60, 100, 110, 120, 255, 0, 9};
    static const u8 cmap[12] = {0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 2};
    static const u8 cdef[26] = {0, 4, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 3, 0, 2, 0, 0, 0, 2, 0, 3, 0, 0, 0, 1};
    for (int i = 0; i < 3; i++) {
        const Cfg *c = i ? &four : &one;
        KBuf f = {0}, head = {0}, code = jpeg2000(c);
        box(&f, "jP  ", "\r\n\x87\n", 4);
        box(&head, "colr", i == 2 ? ycc : rgb, 7);
        if (i == 0) box(&head, "pclr", pclr, 18), box(&head, "cmap", cmap, 12);
        if (i == 1) box(&head, "cdef", cdef, 26);
        box(&f, "jp2h", head.data, head.len), box(&f, "jp2c", code.data, code.len);
        u8 *out = codec_jpx_decode(f.data, f.len, &w, &h, &n, &alpha, &space);
        CHECK(out && w == 20 && h == 16 && space == 2 && n == (i ? 4 : 3) && alpha == (i == 1));
        int ok = 1;
        for (int k = 0; out && k < w * h; k++) {
            int s[4], x = k % w, y = k / w;
            for (int q = 0; q < c->ncomp; q++) s[q] = sample(c, q, x, y);
            const u8 *p = out + k * n;
            if (i == 0) ok &= !memcmp(p, pclr + 6 + s[0] * 3, 3);
            if (i == 1) ok &= p[0] == s[3] && p[1] == s[2] && p[2] == s[1] && p[3] == s[0];
            if (i == 2) ok &= abs(p[0] - (int)K_CLAMP(s[0] + 1.402 * (s[2] - 128), 0, 255)) <= 1;
        }
        CHECK(ok);
        k_free(out);
        for (int k = 0; k < 100; k++) { /* damaged boxes */
            u8 *copy = malloc(f.len);
            memcpy(copy, f.data, f.len);
            for (int q = 0; q < 3; q++) copy[rnd() % (f.len - code.len)] = (u8)rnd();
            k_free(codec_jpx_decode(copy, f.len, &w, &h, &n, &alpha, &space));
            free(copy);
        }
        k_buf_free(&f), k_buf_free(&head), k_buf_free(&code);
    }
}

int main(int argc, char **argv) {
    if (argc > 1) seed = (u32)atoi(argv[1]) | 1; /* other pictures, other damage */
    test_fax();
    test_mq();
    test_generic();
    test_refinement();
    test_symbols();
    test_aggregates();
    test_halftone();
    test_jpx();
    for (int i = 0; i < jb.nowned; i++) k_free(jb.owned[i]);
    k_free(jb.owned);
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
