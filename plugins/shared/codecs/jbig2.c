/* JBIG2: segments, the page they are drawn on, and the public entry point. */
#include "jbig2.h"
#include "codecs.h"

enum {
    SEG_SYMBOLS = 0, SEG_TEXT = 4, SEG_PATTERNS = 16, SEG_HALFTONE = 20, SEG_GENERIC = 36, SEG_REFINEMENT = 40,
    SEG_PAGE = 48, SEG_END_PAGE = 49, SEG_END_FILE = 51, SEG_TABLE = 53
};

typedef struct Segment {
    u32 number;
    int type;
    u32 *refs;
    int nrefs;
    const u8 *d;
    size_t n;
    /* What it left for later ones. */
    SymbolDict *symbols;
    PatternDict *patterns;
    const Huff *table;
    Bm *bitmap; /* of an intermediate region */
} Segment;

typedef struct Dec {
    Jb j;
    Segment *seg;
    int nseg, cseg;
    Bm *page;
    int background;
    int want_w, want_h;
} Dec;

typedef struct Region {
    i64 w, h, x, y;
    int op;
} Region;

static Segment *find(Dec *s, u32 number) {
    for (int i = s->nseg - 1; i >= 0; i--)
        if (s->seg[i].number == number) return &s->seg[i];
    return NULL;
}

/* ---- the page ------------------------------------------------------------ */

static void new_page(Dec *s, i64 w, i64 h, int flags) {
    if (h == UINT32_MAX || h > (i64)s->want_h * 4 + 65536) h = s->want_h; /* striped: grows if needed */
    s->background = flags >> 2 & 1;
    s->page = bm_new(&s->j, w, h);
    if (s->page && s->background) bm_fill(s->page, 1);
}

static void grow_page(Dec *s, i64 h) {
    Bm *b = bm_new(&s->j, s->page->w, h);
    if (!b) return;
    if (s->background) bm_fill(b, 1);
    memcpy(b->d, s->page->d, (size_t)s->page->stride * (size_t)s->page->h);
    s->page = b;
}

/* Immediate regions go to the page, intermediate ones wait to be refined. */
static void finish_region(Dec *s, Segment *g, const Region *r, Bm *b, int intermediate) {
    if (!b) return;
    if (intermediate) {
        g->bitmap = b;
        return;
    }
    if (!s->page) new_page(s, s->want_w, s->want_h, 0); /* the page segment was lost */
    if (!s->page) return;
    if (r->y + b->h > s->page->h && r->y + b->h <= s->want_h) grow_page(s, r->y + b->h);
    bm_compose(s->page, b, r->x, r->y, r->op);
}

/* ---- segments ------------------------------------------------------------ */

static int region_info(Segment *g, Region *r) {
    if (g->n < 17) return 0;
    r->w = k_be32(g->d), r->h = k_be32(g->d + 4);
    r->x = (i32)k_be32(g->d + 8), r->y = (i32)k_be32(g->d + 12);
    r->op = g->d[16] & 7;
    g->d += 17, g->n -= 17;
    return 1;
}

static Bm *generic_region(Dec *s, const Segment *g, const Region *r) {
    const u8 *d = g->d;
    size_t n = g->n;
    if (n < 1) return NULL;
    int flags = *d++, template = flags >> 1 & 3;
    n--;
    if (flags & 1) {
        Bm *b = bm_new(&s->j, r->w, r->h);
        if (b) codec_mmr_region(d, n, b->w, b->h, b->d, (size_t)b->stride);
        return b;
    }
    signed char at[8] = {0};
    size_t nat = template ? 2 : 8;
    MqCtx *cx = jb_alloc(&s->j, GENERIC_CONTEXTS);
    if (n < nat || !cx) return NULL;
    memcpy(at, d, nat);
    Mq m;
    mq_init(&m, d + nat, n - nat);
    return jb_generic(&s->j, &m, cx, r->w, r->h, template, flags >> 3 & 1, at, NULL);
}

static Bm *refinement_region(Dec *s, const Segment *g, const Region *r) {
    const u8 *d = g->d;
    size_t n = g->n;
    if (n < 1) return NULL;
    int flags = *d++, template = flags & 1;
    n--;
    signed char at[4] = {0};
    if (!template) {
        if (n < 4) return NULL;
        memcpy(at, d, 4);
        d += 4, n -= 4;
    }
    const Bm *ref = NULL;
    for (int i = 0; i < g->nrefs; i++) {
        const Segment *q = find(s, g->refs[i]);
        if (q && q->bitmap) ref = q->bitmap;
    }
    if (!ref) { /* refines what is already on the page */
        Bm *b = s->page ? bm_new(&s->j, r->w, r->h) : NULL;
        if (!b) return NULL;
        bm_compose(b, s->page, -r->x, -r->y, OP_REPLACE);
        ref = b;
    }
    MqCtx *cx = jb_alloc(&s->j, REFINE_CONTEXTS);
    if (!cx) return NULL;
    Mq m;
    mq_init(&m, d, n);
    return jb_refine(&s->j, &m, cx, r->w, r->h, template, ref, 0, 0, flags >> 1 & 1, at);
}

static void run(Dec *s, Segment *g) {
    /* Gather what the segments it refers to have to offer. */
    const Bm **sym = NULL;
    int nsym = 0, csym = 0, ntable = 0, ctable = 0;
    const Huff **table = NULL;
    const PatternDict *patterns = NULL;
    const SymbolDict *last = NULL;
    for (int i = 0; i < g->nrefs; i++) {
        const Segment *q = find(s, g->refs[i]);
        if (!q || q == g) continue;
        if (q->symbols && nsym + q->symbols->n < 1 << 21) {
            last = q->symbols;
            for (int k = 0; k < last->n; k++) K_PUSH(sym, nsym, csym, last->sym[k]);
        }
        if (q->table) K_PUSH(table, ntable, ctable, q->table);
        if (q->patterns) patterns = q->patterns;
    }
    Tables tables = {table, ntable, 0};
    Region r = {0, 0, 0, 0, 0};
    /* Region types come in threes: intermediate, immediate, immediate lossless. */
    int intermediate = (g->type & 3) == 0;
    switch (g->type) {
    case SEG_SYMBOLS: g->symbols = jb_symbol_dict(&s->j, g->d, g->n, sym, nsym, last, &tables); break;
    case SEG_PATTERNS: g->patterns = jb_pattern_dict(&s->j, g->d, g->n); break;
    case SEG_TABLE: g->table = huff_segment(&s->j, g->d, g->n); break;
    case SEG_PAGE:
        if (g->n >= 19 && !s->page) new_page(s, k_be32(g->d), k_be32(g->d + 4), g->d[16]);
        break;
    case SEG_TEXT: case SEG_TEXT + 2: case SEG_TEXT + 3:
        if (region_info(g, &r))
            finish_region(s, g, &r, jb_text_region(&s->j, g->d, g->n, r.w, r.h, sym, nsym, &tables), intermediate);
        break;
    case SEG_HALFTONE: case SEG_HALFTONE + 2: case SEG_HALFTONE + 3:
        if (patterns && region_info(g, &r))
            finish_region(s, g, &r, jb_halftone_region(&s->j, g->d, g->n, r.w, r.h, patterns), intermediate);
        break;
    case SEG_GENERIC: case SEG_GENERIC + 2: case SEG_GENERIC + 3:
        if (region_info(g, &r)) finish_region(s, g, &r, generic_region(s, g, &r), intermediate);
        break;
    case SEG_REFINEMENT: case SEG_REFINEMENT + 2: case SEG_REFINEMENT + 3:
        if (region_info(g, &r)) finish_region(s, g, &r, refinement_region(s, g, &r), intermediate);
        break;
    }
    k_free(sym);
    k_free(table);
}

/* A generic region may leave its length unsaid: it ends with a marker that the
 * coder cannot produce, followed by the number of rows. */
static size_t unknown_length(const u8 *d, size_t n) {
    if (n < 18) return n;
    int mmr = d[17] & 1;
    u8 a = mmr ? 0 : 0xFF, b = mmr ? 0 : 0xAC;
    for (size_t i = 18; i + 6 <= n; i++)
        if (d[i] == a && d[i + 1] == b) return i + 6;
    return n;
}

/* Reads one header and moves past the segment. Returns 0 at the end. */
static int header(Dec *s, const u8 **at, const u8 *end, Segment *g) {
    const u8 *p = *at;
    memset(g, 0, sizeof(*g));
    if (end - p < 11) return 0;
    g->number = k_be32(p);
    int flags = p[4];
    g->type = flags & 63;
    p += 5;
    u32 count = *p >> 5;
    if (count == 7) {
        count = k_be32(p) & 0x1FFFFFFF;
        p += 4 + (count + 8) / 8;
    } else p++;
    size_t ref_size = g->number <= 256 ? 1 : g->number <= 65536 ? 2 : 4, page_size = flags & 0x40 ? 4 : 1;
    if (p > end || (u64)(end - p) < (u64)count * ref_size + page_size + 4) return 0;
    if (count && !(g->refs = jb_alloc(&s->j, count * sizeof(u32)))) return 0;
    g->nrefs = (int)count;
    for (u32 i = 0; i < count; i++, p += ref_size)
        g->refs[i] = ref_size == 1 ? *p : ref_size == 2 ? k_be16(p) : k_be32(p);
    p += page_size;
    u32 len = k_be32(p);
    p += 4;
    size_t left = (size_t)(end - p);
    g->d = p;
    g->n = len == UINT32_MAX ? unknown_length(p, left) : K_MIN((size_t)len, left);
    *at = p + g->n;
    return 1;
}

static void run_all(Dec *s, const u8 *d, size_t n) {
    static const u8 magic[8] = {0x97, 'J', 'B', '2', 13, 10, 26, 10};
    const u8 *end = d + n;
    if (n >= 13 && !memcmp(d, magic, 8)) d += d[8] & 2 ? 9 : 13; /* a whole file: not supposed to happen */
    Segment g;
    while (s->nseg < 1 << 20 && header(s, &d, end, &g)) {
        if (g.type == SEG_END_PAGE || g.type == SEG_END_FILE) break;
        K_PUSH(s->seg, s->nseg, s->cseg, g);
        run(s, &s->seg[s->nseg - 1]);
    }
}

u8 *codec_jbig2_decode(const u8 *d, size_t n, const u8 *globals, size_t nglobals, int w, int h) {
    if (w < 1 || h < 1 || w > 1 << 20 || h > 1 << 20) return NULL;
    size_t stride = ((size_t)w + 7) / 8;
    u8 *out = k_try_alloc(stride * (size_t)h);
    if (!out) return NULL;
    Dec *s = k_alloc(sizeof(*s));
    s->want_w = w, s->want_h = h;
    if (globals) run_all(s, globals, nglobals);
    run_all(s, d, n);
    int ok = s->page != NULL;
    if (ok) {
        Bm view = {w, h, (int)stride, out};
        bm_compose(&view, s->page, 0, 0, OP_REPLACE);
    }
    for (int i = 0; i < s->j.nowned; i++) k_free(s->j.owned[i]);
    k_free(s->j.owned), k_free(s->seg);
    k_free(s);
    if (ok) return out;
    k_free(out);
    return NULL;
}
