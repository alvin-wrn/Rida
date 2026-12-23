/* Integers, coded arithmetically (T.88 annex A) or with prefix codes (B). */
#include "jbig2.h"

/* ---- arithmetic ---------------------------------------------------------- */

static int int_bit(Mq *m, IntCtx *c, u32 *prev) {
    int bit = mq_decode(m, &c->cx[*prev]);
    u32 v = *prev << 1 | (u32)bit;
    *prev = *prev < 256 ? v : (v & 511) | 256;
    return bit;
}

i64 jb_int(Mq *m, IntCtx *c) {
    static const struct { int bits, offset; } ranges[6] = {{2, 0}, {4, 4}, {6, 20}, {8, 84}, {12, 340}, {32, 4436}};
    u32 prev = 1;
    i64 v = 0;
    int kind = 0, negative = int_bit(m, c, &prev);
    while (kind < 5 && int_bit(m, c, &prev)) kind++;
    for (int i = 0; i < ranges[kind].bits; i++) v = v << 1 | int_bit(m, c, &prev);
    v += ranges[kind].offset;
    return !negative ? v : v ? -v : JB_OOB;
}

u32 jb_symbol_id(Mq *m, MqCtx *cx, int len) {
    u32 prev = 1;
    for (int i = 0; i < len; i++) prev = prev << 1 | (u32)mq_decode(m, &cx[prev]);
    return prev - (1u << len);
}

/* ---- bits ---------------------------------------------------------------- */

u32 br_bits(BitReader *r, int n) {
    u32 v = 0;
    while (n--) {
        v <<= 1;
        if (r->p >= r->end) {
            r->bad = 1;
            continue;
        }
        v |= *r->p >> (7 - r->bit) & 1;
        if (++r->bit == 8) r->bit = 0, r->p++;
    }
    return v;
}

void br_align(BitReader *r) {
    if (r->bit) r->bit = 0, r->p++;
}

/* ---- prefix codes -------------------------------------------------------- */

const Huff *huff_new(Jb *j, const HuffLine *lines, int n) {
    Huff *h = jb_alloc(j, sizeof(*h));
    if (!h || !(h->order = jb_alloc(j, (size_t)n * sizeof(int)))) return NULL;
    h->line = lines;
    for (int i = 0; i < n; i++) {
        if (lines[i].prefix > 32) return NULL;
        h->count[lines[i].prefix]++;
    }
    int used = n - h->count[0], at = 0;
    i64 code = 0;
    h->count[0] = 0;
    for (int len = 1; len <= 32; len++) { /* codes of a length are consecutive, in table order */
        code = (code + h->count[len - 1]) << 1;
        if (code > INT32_MAX) code = INT32_MAX / 2; /* oversubscribed: garbage in, garbage out */
        h->first[len] = (int)code;
        h->start[len] = at;
        for (int i = 0; at < used && h->count[len] && i < n; i++)
            if (lines[i].prefix == len) h->order[at++] = i;
    }
    return h;
}

i64 huff_read(BitReader *r, const Huff *h) {
    i64 code = 0;
    for (int len = 1; len <= 32 && !r->bad; len++) {
        code = code << 1 | br_bits(r, 1);
        i64 i = code - h->first[len];
        if (i < 0 || i >= h->count[len]) continue;
        const HuffLine *l = &h->line[h->order[h->start[len] + i]];
        if (l->kind == 3) return JB_OOB;
        i64 v = br_bits(r, l->range);
        return l->kind == 1 ? l->low - v : l->low + v;
    }
    r->bad = 1;
    return JB_OOB;
}

#define LOWER(low, prefix) {low, prefix, 32, 1}
#define UPPER(low, prefix) {low, prefix, 32, 2}
#define OOB(prefix) {0, prefix, 0, 3}

static const HuffLine b1[] = {{0, 1, 4, 0}, {16, 2, 8, 0}, {272, 3, 16, 0}, UPPER(65808, 3)};
static const HuffLine b2[] = {{0, 1, 0, 0}, {1, 2, 0, 0}, {2, 3, 0, 0}, {3, 4, 3, 0}, {11, 5, 6, 0}, UPPER(75, 6), OOB(6)};
static const HuffLine b3[] = {{-256, 8, 8, 0}, {0, 1, 0, 0},   {1, 2, 0, 0},  {2, 3, 0, 0}, {3, 4, 3, 0},
                              {11, 5, 6, 0},   LOWER(-257, 8), UPPER(75, 7), OOB(6)};
static const HuffLine b4[] = {{1, 1, 0, 0}, {2, 2, 0, 0}, {3, 3, 0, 0}, {4, 4, 3, 0}, {12, 5, 6, 0}, UPPER(76, 5)};
static const HuffLine b5[] = {{-255, 7, 8, 0}, {1, 1, 0, 0},  {2, 2, 0, 0},   {3, 3, 0, 0},
                              {4, 4, 3, 0},    {12, 5, 6, 0}, LOWER(-256, 7), UPPER(76, 6)};
static const HuffLine b6[] = {{-2048, 5, 10, 0}, {-1024, 4, 9, 0}, {-512, 4, 8, 0}, {-256, 4, 7, 0}, {-128, 5, 6, 0},
                              {-64, 5, 5, 0},    {-32, 4, 5, 0},   {0, 2, 7, 0},    {128, 3, 7, 0},  {256, 3, 8, 0},
                              {512, 4, 9, 0},    {1024, 4, 10, 0}, LOWER(-2049, 6), UPPER(2048, 6)};
static const HuffLine b7[] = {{-1024, 4, 9, 0}, {-512, 3, 8, 0}, {-256, 4, 7, 0},  {-128, 5, 6, 0},  {-64, 5, 5, 0},
                              {-32, 4, 5, 0},   {0, 4, 5, 0},    {32, 5, 5, 0},    {64, 5, 6, 0},    {128, 4, 7, 0},
                              {256, 3, 8, 0},   {512, 3, 9, 0},  {1024, 3, 10, 0}, LOWER(-1025, 5), UPPER(2048, 5)};
static const HuffLine b8[] = {{-15, 8, 3, 0}, {-7, 9, 1, 0}, {-5, 8, 1, 0},  {-3, 9, 0, 0},  {-2, 7, 0, 0},  {-1, 4, 0, 0},
                              {0, 2, 1, 0},   {2, 5, 0, 0},  {3, 6, 0, 0},   {4, 3, 4, 0},   {20, 6, 1, 0},  {22, 4, 4, 0},
                              {38, 4, 5, 0},  {70, 5, 6, 0}, {134, 5, 7, 0}, {262, 6, 7, 0}, {390, 7, 8, 0}, {646, 6, 10, 0},
                              LOWER(-16, 9),  UPPER(1670, 9), OOB(2)};
static const HuffLine b9[] = {{-31, 8, 4, 0}, {-15, 9, 2, 0}, {-11, 8, 2, 0},   {-7, 9, 1, 0}, {-5, 7, 1, 0},
                              {-3, 4, 1, 0},  {-1, 3, 1, 0},  {1, 3, 1, 0},     {3, 5, 1, 0},  {5, 6, 1, 0},
                              {7, 3, 5, 0},   {39, 6, 2, 0},  {43, 4, 5, 0},    {75, 4, 6, 0}, {139, 5, 7, 0},
                              {267, 5, 8, 0}, {523, 6, 8, 0}, {779, 7, 9, 0},   {1291, 6, 11, 0}, LOWER(-32, 9),
                              UPPER(3339, 9), OOB(2)};
static const HuffLine b10[] = {{-21, 7, 4, 0}, {-5, 8, 0, 0},    {-4, 7, 0, 0},    {-3, 5, 0, 0},    {-2, 2, 2, 0},
                               {2, 5, 0, 0},   {3, 6, 0, 0},     {4, 7, 0, 0},     {5, 8, 0, 0},     {6, 2, 6, 0},
                               {70, 5, 5, 0},  {102, 6, 5, 0},   {134, 6, 6, 0},   {198, 6, 7, 0},   {326, 6, 8, 0},
                               {582, 6, 9, 0}, {1094, 6, 10, 0}, {2118, 7, 11, 0}, LOWER(-22, 8),    UPPER(4166, 8),
                               OOB(2)};
static const HuffLine b11[] = {{1, 1, 0, 0},  {2, 2, 1, 0},  {4, 4, 0, 0},  {5, 4, 1, 0},  {7, 5, 1, 0}, {9, 5, 2, 0}, {13, 6, 2, 0},
                               {17, 7, 2, 0}, {21, 7, 3, 0}, {29, 7, 4, 0}, {45, 7, 5, 0}, {77, 7, 6, 0}, UPPER(141, 7)};
static const HuffLine b12[] = {{1, 1, 0, 0},  {2, 2, 0, 0},  {3, 3, 1, 0},  {5, 5, 0, 0},  {6, 5, 1, 0}, {8, 6, 1, 0}, {10, 7, 0, 0},
                               {11, 7, 1, 0}, {13, 7, 2, 0}, {17, 7, 3, 0}, {25, 7, 4, 0}, {41, 8, 5, 0}, UPPER(73, 8)};
static const HuffLine b13[] = {{1, 1, 0, 0},  {2, 3, 0, 0},  {3, 4, 0, 0},  {4, 5, 0, 0},  {5, 4, 1, 0}, {7, 3, 3, 0}, {15, 6, 1, 0},
                               {17, 6, 2, 0}, {21, 6, 3, 0}, {29, 6, 4, 0}, {45, 6, 5, 0}, {77, 7, 6, 0}, UPPER(141, 7)};
static const HuffLine b14[] = {{-2, 3, 0, 0}, {-1, 3, 0, 0}, {0, 1, 0, 0}, {1, 3, 0, 0}, {2, 3, 0, 0}};
static const HuffLine b15[] = {{-24, 7, 4, 0}, {-8, 6, 2, 0}, {-4, 5, 1, 0}, {-2, 4, 0, 0}, {-1, 3, 0, 0},
                               {0, 1, 0, 0},   {1, 3, 0, 0},  {2, 4, 0, 0},  {3, 5, 1, 0},  {5, 6, 2, 0},
                               {9, 7, 4, 0},   LOWER(-25, 7), UPPER(25, 7)};

static const struct { const HuffLine *line; int n; } standard[15] = {
    {b1, K_COUNT(b1)},   {b2, K_COUNT(b2)},   {b3, K_COUNT(b3)},   {b4, K_COUNT(b4)},   {b5, K_COUNT(b5)},
    {b6, K_COUNT(b6)},   {b7, K_COUNT(b7)},   {b8, K_COUNT(b8)},   {b9, K_COUNT(b9)},   {b10, K_COUNT(b10)},
    {b11, K_COUNT(b11)}, {b12, K_COUNT(b12)}, {b13, K_COUNT(b13)}, {b14, K_COUNT(b14)}, {b15, K_COUNT(b15)}};

const Huff *huff_standard(Jb *j, int number) { return huff_new(j, standard[number - 1].line, standard[number - 1].n); }

const Huff *huff_segment(Jb *j, const u8 *d, size_t n) {
    if (n < 9) return NULL;
    int flags = d[0], prefix_bits = (flags >> 1 & 7) + 1, range_bits = (flags >> 4 & 7) + 1, count = 0, cap = 0;
    i64 low = (i32)k_be32(d + 1), high = (i32)k_be32(d + 5), at = low;
    BitReader r = {d + 9, d + n, 0, 0};
    HuffLine *tmp = NULL;
    while (at < high && !r.bad && count < 65536) {
        HuffLine l = {(int)at, 0, 0, 0};
        l.prefix = (u8)br_bits(&r, prefix_bits);
        l.range = (u8)br_bits(&r, range_bits);
        if (l.range > 32) r.bad = 1;
        else at += (i64)1 << l.range;
        K_PUSH(tmp, count, cap, l);
    }
    HuffLine lower = {(int)K_MAX(low - 1, INT32_MIN), (u8)br_bits(&r, prefix_bits), 32, 1};
    HuffLine upper = {(int)K_MIN(at, INT32_MAX), (u8)br_bits(&r, prefix_bits), 32, 2};
    K_PUSH(tmp, count, cap, lower);
    K_PUSH(tmp, count, cap, upper);
    if (flags & 1) {
        HuffLine oob = {0, (u8)br_bits(&r, prefix_bits), 0, 3};
        K_PUSH(tmp, count, cap, oob);
    }
    HuffLine *lines = r.bad ? NULL : jb_alloc(j, (size_t)count * sizeof(*lines));
    if (lines) memcpy(lines, tmp, (size_t)count * sizeof(*lines));
    k_free(tmp);
    return lines ? huff_new(j, lines, count) : NULL;
}
