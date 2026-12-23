/* Internal interfaces of the JBIG2 decoder (ITU-T T.88). Names of parameters
 * follow the recommendation where that helps to compare. */
#ifndef CODECS_JBIG2_H
#define CODECS_JBIG2_H

#include "kit/base.h"
#include "mmr.h"
#include "mq.h"

/* Everything allocated while decoding one picture; freed together. */
typedef struct Jb {
    void **owned;
    int nowned, cowned;
    size_t bytes;
} Jb;
void *jb_alloc(Jb *j, size_t size); /* zeroed; NULL when the file asks for too much */

/* ---- bitmaps (jbig2_bitmap.c): packed, 1 = black ---- */

typedef struct Bm {
    int w, h, stride;
    u8 *d;
} Bm;
enum { OP_OR, OP_AND, OP_XOR, OP_XNOR, OP_REPLACE };
Bm *bm_new(Jb *j, i64 w, i64 h);
void bm_fill(Bm *b, int value);
void bm_compose(Bm *dst, const Bm *src, i64 x, i64 y, int op);
static inline int bm_get(const Bm *b, int x, int y) {
    if (x < 0 || y < 0 || x >= b->w || y >= b->h) return 0;
    return b->d[(size_t)y * (size_t)b->stride + (size_t)(x >> 3)] >> (7 - (x & 7)) & 1;
}
/* One byte per pixel: columns x0 to x0 + n of a row, 0 outside. */
void bm_unpack(const Bm *b, int x0, int y, int n, u8 *out);
void bm_pack(Bm *b, int y, const u8 *row);

/* ---- integers (jbig2_huffman.c) ---- */

#define JB_OOB INT64_MAX /* the "out of band" value that ends lists */

typedef struct IntCtx { MqCtx cx[512]; } IntCtx;
i64 jb_int(Mq *m, IntCtx *c);
u32 jb_symbol_id(Mq *m, MqCtx *cx, int len);

typedef struct BitReader {
    const u8 *p, *end;
    int bit; /* used bits of *p */
    int bad; /* read past the end */
} BitReader;
u32 br_bits(BitReader *r, int n);
void br_align(BitReader *r);

typedef struct HuffLine {
    int low;
    u8 prefix, range, kind; /* kind: 0 value, 1 lower range, 2 upper range, 3 OOB */
} HuffLine;
typedef struct Huff {
    const HuffLine *line;
    int *order; /* lines by code */
    int count[33], first[33], start[33];
} Huff;
const Huff *huff_new(Jb *j, const HuffLine *lines, int n);
const Huff *huff_standard(Jb *j, int number);           /* tables B.1 to B.15 */
const Huff *huff_segment(Jb *j, const u8 *d, size_t n); /* a table segment */
i64 huff_read(BitReader *r, const Huff *h);

/* ---- regions ---- */

/* jbig2_generic.c. The result may be incomplete if the data ended early. */
Bm *jb_generic(Jb *j, Mq *m, MqCtx *cx, i64 w, i64 h, int template, int tpgd, const signed char *at, const Bm *skip);
Bm *jb_refine(Jb *j, Mq *m, MqCtx *cx, i64 w, i64 h, int template, const Bm *ref, i64 dx, i64 dy, int tpgr,
              const signed char *at);
#define GENERIC_CONTEXTS 65536
#define REFINE_CONTEXTS 8192

/* jbig2_symbols.c */
typedef struct SymbolDict {
    int n;
    const Bm **sym;
    MqCtx *generic, *refine; /* kept for a later dictionary, or NULL */
} SymbolDict;
typedef struct Tables { /* custom Huffman tables a segment refers to, used in order */
    const Huff **v;
    int n, next;
} Tables;
SymbolDict *jb_symbol_dict(Jb *j, const u8 *d, size_t n, const Bm **in, int nin, const SymbolDict *previous, Tables *t);
Bm *jb_text_region(Jb *j, const u8 *d, size_t n, i64 w, i64 h, const Bm **sym, int nsym, Tables *t);

/* jbig2_halftone.c */
typedef struct PatternDict {
    int n;
    Bm **pat;
} PatternDict;
PatternDict *jb_pattern_dict(Jb *j, const u8 *d, size_t n);
Bm *jb_halftone_region(Jb *j, const u8 *d, size_t n, i64 w, i64 h, const PatternDict *p);

static inline int jb_log2_ceil(u32 n) {
    int b = 0;
    while (b < 31 && (1u << b) < n) b++;
    return b;
}

#endif
