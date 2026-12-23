/*
 * CCITT T.4 (Group 3) and T.6 (Group 4) fax decoder.
 *
 * A row is a list of the positions where the colour changes, starting from
 * white. Two dimensional coding is defined on those positions, so the previous
 * row is needed only in that form, and pixels are written once per row.
 */
#include "codecs.h"
#include "mmr.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- code tables --------------------------------------------------------- */

/* Written as in the recommendation: easy to compare with it. Entry i is a run
 * of i pixels up to 63, then of (i - 63) * 64. */
static const char *const white_codes[] = {
    "00110101", "000111", "0111", "1000", "1011", "1100", "1110", "1111", "10011", "10100", "00111", "01000", "001000",
    "000011", "110100", "110101", "101010", "101011", "0100111", "0001100", "0001000", "0010111", "0000011", "0000100",
    "0101000", "0101011", "0010011", "0100100", "0011000", "00000010", "00000011", "00011010", "00011011", "00010010",
    "00010011", "00010100", "00010101", "00010110", "00010111", "00101000", "00101001", "00101010", "00101011",
    "00101100", "00101101", "00000100", "00000101", "00001010", "00001011", "01010010", "01010011", "01010100",
    "01010101", "00100100", "00100101", "01011000", "01011001", "01011010", "01011011", "01001010", "01001011",
    "00110010", "00110011", "00110100",
    /* make-up codes, 64 to 1728 */
    "11011", "10010", "010111", "0110111", "00110110", "00110111", "01100100", "01100101", "01101000", "01100111",
    "011001100", "011001101", "011010010", "011010011", "011010100", "011010101", "011010110", "011010111",
    "011011000", "011011001", "011011010", "011011011", "010011000", "010011001", "010011010", "011000", "010011011"};

static const char *const black_codes[] = {
    "0000110111", "010", "11", "10", "011", "0011", "0010", "00011", "000101", "000100", "0000100", "0000101",
    "0000111", "00000100", "00000111", "000011000", "0000010111", "0000011000", "0000001000", "00001100111",
    "00001101000", "00001101100", "00000110111", "00000101000", "00000010111", "00000011000", "000011001010",
    "000011001011", "000011001100", "000011001101", "000001101000", "000001101001", "000001101010", "000001101011",
    "000011010010", "000011010011", "000011010100", "000011010101", "000011010110", "000011010111", "000001101100",
    "000001101101", "000011011010", "000011011011", "000001010100", "000001010101", "000001010110", "000001010111",
    "000001100100", "000001100101", "000001010010", "000001010011", "000000100100", "000000110111", "000000111000",
    "000000100111", "000000101000", "000001011000", "000001011001", "000000101011", "000000101100", "000001011010",
    "000001100110", "000001100111",
    /* make-up codes, 64 to 1728 */
    "0000001111", "000011001000", "000011001001", "000001011011", "000000110011", "000000110100", "000000110101",
    "0000001101100", "0000001101101", "0000001001010", "0000001001011", "0000001001100", "0000001001101",
    "0000001110010", "0000001110011", "0000001110100", "0000001110101", "0000001110110", "0000001110111",
    "0000001010010", "0000001010011", "0000001010100", "0000001010101", "0000001011010", "0000001011011",
    "0000001100100", "0000001100101"};

/* 1792 to 2560, for both colours. */
static const char *const long_codes[] = {"00000001000",  "00000001100",  "00000001101",  "000000010010", "000000010011",
                                         "000000010100", "000000010101", "000000010110", "000000010111", "000000011100",
                                         "000000011101", "000000011110", "000000011111"};

#define RUN_BITS 13
/* Indexed by the next bits; a length of 0 marks what is not a code. */
static u16 run_table[2][1 << RUN_BITS];
static u8 run_length[2][1 << RUN_BITS];
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

static void add_code(int color, const char *code, int run) {
    int len = (int)strlen(code), v = 0;
    for (int i = 0; i < len; i++) v = v << 1 | (code[i] - '0');
    v <<= RUN_BITS - len;
    for (int i = 0; i < 1 << (RUN_BITS - len); i++) {
        run_table[color][v + i] = (u16)run;
        run_length[color][v + i] = (u8)len;
    }
}

static BOOL CALLBACK build_tables(PINIT_ONCE o, void *arg, void **ctx) {
    (void)o, (void)arg, (void)ctx;
    for (int i = 0; i < K_COUNT(white_codes); i++) {
        int run = i < 64 ? i : (i - 63) * 64;
        add_code(0, white_codes[i], run);
        add_code(1, black_codes[i], run);
    }
    for (int i = 0; i < K_COUNT(long_codes); i++) {
        add_code(0, long_codes[i], 1792 + i * 64);
        add_code(1, long_codes[i], 1792 + i * 64);
    }
    return TRUE;
}

/* ---- bits ---------------------------------------------------------------- */

typedef struct Bits {
    const u8 *d;
    size_t n;
    u64 pos, end; /* in bits */
} Bits;

/* Up to 24 bits without consuming them; zeros past the end. */
static u32 peek(const Bits *b, int count) {
    size_t at = (size_t)(b->pos >> 3);
    u32 v = 0;
    for (size_t i = 0; i < 4; i++) v = v << 8 | (at + i < b->n ? b->d[at + i] : 0);
    v <<= b->pos & 7;
    return v >> (32 - count);
}

/* A whole run, make-up codes included; -1 when the bits are not a code. */
static int read_run(Bits *b, int color) {
    int total = 0;
    for (;;) {
        u32 v = peek(b, RUN_BITS);
        int len = run_length[color][v], run = run_table[color][v];
        if (!len || b->pos >= b->end) return -1;
        b->pos += (u64)len;
        total += run;
        if (run < 64) return total;
        if (total > 1 << 24) return -1;
    }
}

/* ---- rows ---------------------------------------------------------------- */

typedef struct Row {
    int *at; /* strictly increasing; followed by at least four copies of w */
    int n;
} Row;

/* A run of length zero is not a colour change: it cancels the previous one. */
static void push(Row *r, int pos) {
    if (r->n && r->at[r->n - 1] >= pos) r->n--;
    else r->at[r->n++] = pos;
}

static void finish_row(Row *r, int w) {
    while (r->n && r->at[r->n - 1] >= w) r->n--;
    for (int i = 0; i < 4; i++) r->at[r->n + i] = w;
}

/* Both return 0 on a damaged row, which then holds what came before. */
static int row_1d(Bits *b, Row *cur, int w) {
    int a0 = 0, color = 0;
    cur->n = 0;
    while (a0 < w) {
        int run = read_run(b, color);
        if (run < 0) return 0;
        a0 = K_MIN(a0 + run, w);
        push(cur, a0);
        color ^= 1;
    }
    return 1;
}

static int row_2d(Bits *b, const Row *ref, Row *cur, int w) {
    /* a0 starts on an imaginary pixel before the row. */
    int a0 = -1, color = 0, i = 0;
    cur->n = 0;
    while (a0 < w) {
        /* b1: first change of the reference row right of a0 and towards the
         * colour opposite to the current one. */
        i = K_MAX((i & ~1) - 2, 0) | color;
        while (i < ref->n && ref->at[i] <= a0) i += 2;
        int b1 = i < ref->n ? ref->at[i] : w;
        int b2 = i + 1 < ref->n ? ref->at[i + 1] : w;
        u32 v = peek(b, 7);
        int len, d;
        if (b->pos >= b->end) return 0;
        if (v >> 6) len = 1, d = 0;
        else if (v >> 4 == 3) len = 3, d = 1;
        else if (v >> 4 == 2) len = 3, d = -1;
        else if (v >> 4 == 1) {
            b->pos += 3;
            int r1 = read_run(b, color), r2 = r1 < 0 ? -1 : read_run(b, !color);
            if (r1 < 0) return 0;
            int a1 = K_MIN(K_MAX(a0, 0) + r1, w);
            push(cur, a1);
            if (r2 < 0) return 0;
            a0 = K_MIN(a1 + r2, w);
            push(cur, a0);
            continue;
        } else if (v >> 3 == 1) {
            b->pos += 4;
            a0 = b2;
            continue;
        } else if (v >> 1 == 3) len = 6, d = 2;
        else if (v >> 1 == 2) len = 6, d = -2;
        else if (v == 3) len = 7, d = 3;
        else if (v == 2) len = 7, d = -3;
        else return 0; /* end of data, or the uncompressed mode nobody writes */
        b->pos += (u64)len;
        int a1 = K_MIN(b1 + d, w);
        if (a1 < K_MAX(a0, 0)) return 0;
        push(cur, a1);
        a0 = a1;
        color ^= 1;
        if (a0 == 0 && color == 0) return 0; /* two changes at 0: no progress */
    }
    return 1;
}

static void paint(u8 *out, const Row *r, int w) {
    for (int i = 0; i < r->n; i += 2) {
        int x0 = r->at[i], x1 = i + 1 < r->n ? r->at[i + 1] : w;
        if (x0 >= x1) continue;
        int b0 = x0 >> 3, b1 = (x1 - 1) >> 3;
        u8 m0 = (u8)(0xFF >> (x0 & 7)), m1 = (u8)(0xFF << (7 - ((x1 - 1) & 7)));
        if (b0 == b1) {
            out[b0] |= m0 & m1;
            continue;
        }
        out[b0] |= m0;
        memset(out + b0 + 1, 0xFF, (size_t)(b1 - b0 - 1));
        out[b1] |= m1;
    }
}

static int bits_init(Bits *b, const u8 *d, size_t n) {
    Bits v = {d, n, 0, (u64)n * 8};
    *b = v;
    return InitOnceExecuteOnce(&once, build_tables, NULL, NULL);
}

static int rows_alloc(Row *a, Row *b, int w) {
    a->at = k_try_alloc(((size_t)w + 8) * sizeof(int));
    b->at = k_try_alloc(((size_t)w + 8) * sizeof(int));
    a->n = b->n = 0;
    if (a->at && b->at) return 1;
    k_free(a->at), k_free(b->at);
    return 0;
}

size_t codec_mmr_region(const u8 *d, size_t n, int w, int h, u8 *out, size_t stride) {
    Bits b;
    Row ref, cur;
    if (w < 1 || h < 1 || !bits_init(&b, d, n) || !rows_alloc(&ref, &cur, w)) return n;
    finish_row(&ref, w);
    for (int y = 0; y < h; y++) {
        int ok = row_2d(&b, &ref, &cur, w);
        finish_row(&cur, w);
        paint(out + (size_t)y * stride, &cur, w);
        if (!ok) break;
        Row t = ref;
        ref = cur, cur = t;
    }
    k_free(ref.at), k_free(cur.at);
    if (peek(&b, 24) == 0x001001) b.pos += 24;
    return K_MIN((size_t)((b.pos + 7) >> 3), n);
}

/* ---- the PDF filter ------------------------------------------------------ */

/* Skips fill bits and an EOL code if they come next. */
static int skip_eol(Bits *b) {
    u64 p = b->pos;
    if (peek(b, 11)) return 0;
    while (b->pos < b->end && !peek(b, 1)) b->pos++;
    if (b->pos < b->end) {
        b->pos++;
        return 1;
    }
    b->pos = p;
    return 0;
}

/* After damage: looks for the next EOL. */
static int resync(Bits *b) {
    while (b->pos + 12 <= b->end) {
        if (skip_eol(b)) return 1;
        b->pos++;
    }
    return 0;
}

u8 *codec_ccitt_decode(const u8 *d, size_t n, int k, int columns, int rows, int black_is_1, int byte_align,
                       int end_of_line, int *out_rows) {
    const size_t limit = (size_t)1 << 29;
    Bits b;
    Row ref, cur;
    int w = columns;
    (void)end_of_line; /* EOL codes are recognised whether announced or not */
    if (out_rows) *out_rows = 0;
    if (w < 1 || w > 1 << 20 || !n || !bits_init(&b, d, n)) return NULL;
    size_t stride = ((size_t)w + 7) / 8;
    if (rows < 0) rows = 0;
    if ((size_t)rows > limit / stride) return NULL;
    size_t cap = rows ? (size_t)rows : 1024;
    u8 *out = k_try_alloc(cap * stride);
    if (!out) return NULL;
    if (!rows_alloc(&ref, &cur, w)) {
        k_free(out);
        return NULL;
    }
    finish_row(&ref, w);
    int y = 0;
    while (b.pos < b.end && (!rows || y < rows)) {
        int two_d = k < 0, ok, eol = 0;
        if (byte_align) {
            /* Some writers do not align the mark that ends the page. */
            if (y && peek(&b, 24) == (k > 0 ? 0x001800 : 0x001001)) break;
            b.pos = (b.pos + 7) & ~(u64)7;
        }
        if (k < 0) {
            if (peek(&b, 12) == 1) break;
        } else {
            while (skip_eol(&b)) {
                if (k > 0) two_d = !peek(&b, 1), b.pos++;
                eol++;
            }
            if (eol > 1 && y) break; /* RTC: six EOL in a row end the page */
            if (!eol && k > 0) two_d = !peek(&b, 1), b.pos++;
            if (b.pos >= b.end) break;
        }
        if ((size_t)y == cap) {
            if (cap * 2 * stride > limit) break;
            out = k_realloc(out, cap * 2 * stride);
            memset(out + cap * stride, 0, cap * stride);
            cap *= 2;
        }
        ok = two_d ? row_2d(&b, &ref, &cur, w) : row_1d(&b, &cur, w);
        finish_row(&cur, w);
        if (!ok && b.pos >= b.end && !cur.n && !rows) break; /* padding after the last row */
        paint(out + (size_t)y * stride, &cur, w);
        y++;
        if (!ok) {
            if (k < 0) break; /* everything after depends on this row */
            if (!resync(&b)) break;
            b.pos -= 12; /* let the loop see the EOL, and the tag bit after it */
        }
        Row t = ref;
        ref = cur, cur = t;
    }
    k_free(ref.at), k_free(cur.at);
    if (!y) {
        k_free(out);
        return NULL;
    }
    if (!rows) rows = y;
    if (!black_is_1)
        for (size_t i = 0; i < (size_t)rows * stride; i++) out[i] ^= 0xFF;
    if (out_rows) *out_rows = rows;
    return out;
}
