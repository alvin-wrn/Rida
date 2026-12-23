/* Symbol dictionaries and the text regions that place their symbols. */
#include "jbig2.h"

#define MAX_SYMBOLS (1 << 20)
#define COMPOSE_BUDGET ((i64)1 << 30) /* bytes: a damaged count could keep us busy for hours */

enum { BOTTOM_LEFT, TOP_LEFT, BOTTOM_RIGHT, TOP_RIGHT };

/* Contexts live as long as the segment, across all its aggregate symbols. */
typedef struct TextCtx {
    IntCtx dt, fs, ds, it, ri, rdw, rdh, rdx, rdy;
    MqCtx *id;
} TextCtx;

typedef struct Text {
    int huffman, refine, log_strips, corner, transposed, op, background, spacing, template;
    signed char at[4];
    i64 count;
    const Bm **sym;
    int nsym, id_len;
    Mq *m; /* arithmetic coding */
    TextCtx *cx;
    MqCtx *refine_cx;
    BitReader *r; /* Huffman coding */
    const Huff *fs, *ds, *dt, *rdw, *rdh, *rdx, *rdy, *rsize, *id;
} Text;

static i64 value(const Text *t, const Huff *h, IntCtx *c) { return t->huffman ? huff_read(t->r, h) : jb_int(t->m, c); }

/* Out of band where it makes no sense, or absurd: treated as damage. */
static int sane(i64 v) { return v > -((i64)1 << 33) && v < (i64)1 << 33; }

static u32 read_id(const Text *t) {
    if (!t->huffman) return jb_symbol_id(t->m, t->cx->id, t->id_len);
    if (t->id) {
        i64 v = huff_read(t->r, t->id);
        return v < 0 || v > UINT32_MAX ? UINT32_MAX : (u32)v;
    }
    return br_bits(t->r, t->id_len);
}

/* A refined copy of a symbol. With Huffman coding the pixels are still coded
 * arithmetically, in a stretch of bytes of their own. */
static const Bm *refined(Jb *j, const Text *t, const Bm *base, i64 w, i64 h, i64 dx, i64 dy) {
    if (!t->huffman) return jb_refine(j, t->m, t->refine_cx, w, h, t->template, base, dx, dy, 0, t->at);
    i64 size = huff_read(t->r, t->rsize);
    br_align(t->r);
    if (t->r->bad || size < 0 || size > t->r->end - t->r->p) return NULL;
    Mq m;
    mq_init(&m, t->r->p, (size_t)size);
    t->r->p += size;
    return jb_refine(j, &m, t->refine_cx, w, h, t->template, base, dx, dy, 0, t->at);
}

static Bm *text(Jb *j, const Text *t, i64 w, i64 h) {
    Bm *out = bm_new(j, w, h);
    if (!out) return NULL;
    if (t->background) bm_fill(out, 1);
    i64 strips = (i64)1 << t->log_strips, first = 0, done = 0, budget = COMPOSE_BUDGET;
    i64 v = value(t, t->dt, &t->cx->dt), strip;
    if (!sane(v)) return out;
    strip = -v * strips;
    while (done < t->count) {
        v = value(t, t->dt, &t->cx->dt);
        if (!sane(v)) return out;
        strip += v * strips;
        i64 s = 0;
        for (int n = 0;; n++) {
            if (t->huffman ? t->r->bad : mq_eof(t->m)) return out;
            if (!n) {
                v = value(t, t->fs, &t->cx->fs);
                if (!sane(v)) return out;
                s = first += v;
            } else {
                v = value(t, t->ds, &t->cx->ds);
                if (v == JB_OOB) break;
                s += v + t->spacing;
            }
            if (!sane(s) || !sane(strip) || done >= t->count) return out;
            i64 at = !t->log_strips ? 0 : t->huffman ? (i64)br_bits(t->r, t->log_strips) : jb_int(t->m, &t->cx->it);
            if (!sane(at)) return out;
            at += strip;
            u32 id = read_id(t);
            const Bm *b = id < (u32)t->nsym ? t->sym[id] : NULL;
            i64 again = !t->refine ? 0 : t->huffman ? (i64)br_bits(t->r, 1) : jb_int(t->m, &t->cx->ri);
            if (again) {
                i64 dw = value(t, t->rdw, &t->cx->rdw), dh = value(t, t->rdh, &t->cx->rdh);
                i64 dx = value(t, t->rdx, &t->cx->rdx), dy = value(t, t->rdy, &t->cx->rdy);
                if (!b || !sane(dw) || !sane(dh) || !sane(dx) || !sane(dy)) return out;
                b = refined(j, t, b, b->w + dw, b->h + dh, (dw >> 1) + dx, (dh >> 1) + dy);
                if (!b) return out;
            }
            done++;
            if (!b) continue; /* its dictionary was damaged: leave a hole */
            budget -= (i64)b->stride * b->h + 16;
            if (budget < 0) return out;
            int right = t->corner == TOP_RIGHT || t->corner == BOTTOM_RIGHT;
            int bottom = t->corner == BOTTOM_LEFT || t->corner == BOTTOM_RIGHT;
            /* The pen moves over the symbol before or after stamping it,
             * depending on which of its corners the position refers to. */
            i64 advance = t->transposed ? b->h - 1 : b->w - 1;
            int before = t->transposed ? bottom : right;
            if (before) s += advance;
            i64 x = t->transposed ? at : s, y = t->transposed ? s : at;
            if (right) x -= b->w - 1;
            if (bottom) y -= b->h - 1;
            bm_compose(out, b, x, y, t->op);
            if (!before) s += advance;
        }
    }
    return out;
}

/* ---- text region segment ------------------------------------------------- */

static const Huff *pick(Jb *j, Tables *t, int choice, int user, int a, int b, int c) {
    if (choice == user) return t->next < t->n ? t->v[t->next++] : NULL;
    int number = choice == 0 ? a : choice == 1 ? b : c;
    return number ? huff_standard(j, number) : NULL;
}

/* The prefix codes of the symbols are themselves run-length and prefix coded. */
static const Huff *symbol_codes(Jb *j, BitReader *r, int n) {
    HuffLine runs[35];
    for (int i = 0; i < 35; i++) {
        HuffLine l = {i, (u8)br_bits(r, 4), 0, 0};
        runs[i] = l;
    }
    const Huff *h = huff_new(j, runs, 35);
    HuffLine *lines = jb_alloc(j, ((size_t)n + 1) * sizeof(*lines));
    if (!h || !lines) return NULL;
    for (int i = 0; i < n;) {
        i64 v = huff_read(r, h);
        if (r->bad) return NULL;
        int len = 0, times = 1;
        if (v < 32) len = (int)v;
        else if (v == 32) len = i ? lines[i - 1].prefix : 0, times = 3 + (int)br_bits(r, 2);
        else if (v == 33) times = 3 + (int)br_bits(r, 3);
        else times = 11 + (int)br_bits(r, 7);
        for (; times-- && i < n; i++) lines[i].low = i, lines[i].prefix = (u8)len;
    }
    br_align(r);
    return huff_new(j, lines, n);
}

Bm *jb_text_region(Jb *j, const u8 *d, size_t n, i64 w, i64 h, const Bm **sym, int nsym, Tables *tables) {
    const u8 *end = d + n;
    if (n < 6) return NULL;
    int flags = k_be16(d), codes = 0;
    d += 2;
    Text t = {0};
    t.huffman = flags & 1, t.refine = flags >> 1 & 1;
    t.log_strips = flags >> 2 & 3, t.corner = flags >> 4 & 3, t.transposed = flags >> 6 & 1;
    t.op = flags >> 7 & 3, t.background = flags >> 9 & 1;
    t.spacing = (flags >> 10 & 31) - (flags >> 14 & 1) * 32;
    t.template = flags >> 15 & 1;
    t.sym = sym, t.nsym = nsym;
    if (t.huffman) codes = k_be16(d), d += 2;
    if (t.refine && !t.template) {
        if (end - d < 4) return NULL;
        memcpy(t.at, d, 4), d += 4;
    }
    if (end - d < 4) return NULL;
    t.count = k_be32(d), d += 4;
    t.refine_cx = jb_alloc(j, REFINE_CONTEXTS);
    t.cx = jb_alloc(j, sizeof(*t.cx));
    if (!t.refine_cx || !t.cx) return NULL;
    BitReader r = {d, end, 0, 0};
    Mq m;
    if (t.huffman) {
        t.r = &r;
        t.fs = pick(j, tables, codes & 3, 3, 6, 7, 0);
        t.ds = pick(j, tables, codes >> 2 & 3, 3, 8, 9, 10);
        t.dt = pick(j, tables, codes >> 4 & 3, 3, 11, 12, 13);
        t.rdw = pick(j, tables, codes >> 6 & 3, 3, 14, 15, 0);
        t.rdh = pick(j, tables, codes >> 8 & 3, 3, 14, 15, 0);
        t.rdx = pick(j, tables, codes >> 10 & 3, 3, 14, 15, 0);
        t.rdy = pick(j, tables, codes >> 12 & 3, 3, 14, 15, 0);
        t.rsize = pick(j, tables, codes >> 14 & 1, 1, 1, 0, 0);
        t.id = symbol_codes(j, &r, nsym);
        if (!t.fs || !t.ds || !t.dt || !t.rdw || !t.rdh || !t.rdx || !t.rdy || !t.rsize || !t.id) return NULL;
    } else {
        t.id_len = jb_log2_ceil((u32)nsym);
        if (!(t.cx->id = jb_alloc(j, (size_t)2 << t.id_len))) return NULL;
        mq_init(&m, d, (size_t)(end - d));
        t.m = &m;
    }
    return text(j, &t, w, h);
}

/* ---- symbol dictionary segment ------------------------------------------- */

typedef struct Dict {
    int huffman, aggregate, template, refine_template;
    signed char at[8], refine_at[4];
    u32 nexport, nnew;
    int nin, done;
    const Bm **sym; /* imported, then new */
    MqCtx *generic, *refine;
    Mq m;
    BitReader r;
    struct { IntCtx dh, dw, ex, ai; } *cx;
    const Huff *dh, *dw, *size, *instances;
    Text text; /* set up once for the aggregate symbols */
} Dict;

static i64 dict_value(Dict *s, const Huff *h, IntCtx *c) { return s->huffman ? huff_read(&s->r, h) : jb_int(&s->m, c); }

/* A symbol made of refined earlier ones. */
static const Bm *aggregate(Jb *j, Dict *s, i64 w, i64 h) {
    Text *t = &s->text;
    i64 n = dict_value(s, s->instances, &s->cx->ai);
    if (!sane(n) || n < 1) return NULL;
    t->nsym = s->nin + s->done;
    if (n > 1) {
        t->count = n;
        return text(j, t, w, h);
    }
    u32 id = read_id(t);
    i64 dx = value(t, t->rdx, &t->cx->rdx), dy = value(t, t->rdy, &t->cx->rdy);
    if (id >= (u32)t->nsym || !s->sym[id] || !sane(dx) || !sane(dy)) return NULL;
    return refined(j, t, s->sym[id], w, h, dx, dy);
}

/* A whole height class as one picture, cut into symbols of the given widths. */
static int collective(Jb *j, Dict *s, i64 total, i64 h, const i64 *widths, int n) {
    i64 size = huff_read(&s->r, s->size);
    br_align(&s->r);
    Bm *b = bm_new(j, total, h);
    if (!b || s->r.bad || size < 0) return 0;
    size_t left = (size_t)(s->r.end - s->r.p);
    if (!size) { /* not compressed */
        size_t raw = (size_t)b->stride * (size_t)b->h;
        if (raw > left) return 0;
        memcpy(b->d, s->r.p, raw);
        s->r.p += raw;
    } else {
        if ((u64)size > left) return 0;
        codec_mmr_region(s->r.p, (size_t)size, b->w, b->h, b->d, (size_t)b->stride);
        s->r.p += size;
    }
    i64 x = 0;
    for (int i = 0; i < n; i++) {
        Bm *c = bm_new(j, widths[i], h);
        if (!c) return 0;
        bm_compose(c, b, -x, 0, OP_REPLACE);
        s->sym[s->nin + s->done++] = c;
        x += widths[i];
    }
    return 1;
}

static void read_symbols(Jb *j, Dict *s) {
    i64 h = 0, *widths = s->huffman && !s->aggregate ? jb_alloc(j, ((size_t)s->nnew + 1) * sizeof(i64)) : NULL;
    if (s->huffman && !s->aggregate && !widths) return;
    while (s->done < (int)s->nnew) {
        i64 v = dict_value(s, s->dh, &s->cx->dh), w = 0, total = 0;
        int in_class = 0;
        if (!sane(v)) return;
        h += v;
        if (h < 0 || h > 1 << 20) return;
        for (;;) {
            if (s->huffman ? s->r.bad : mq_eof(&s->m)) return;
            v = dict_value(s, s->dw, &s->cx->dw);
            if (v == JB_OOB) break;
            w += v;
            if (w < 0 || w > 1 << 20 || s->done + in_class >= (int)s->nnew) return;
            if (widths) {
                widths[in_class++] = w;
                total += w;
                continue;
            }
            const Bm *b = s->aggregate ? aggregate(j, s, w, h)
                                       : jb_generic(j, &s->m, s->generic, w, h, s->template, 0, s->at, NULL);
            if (!b) return;
            s->sym[s->nin + s->done++] = b;
        }
        if (widths && in_class && !collective(j, s, total, h, widths, in_class)) return;
    }
}

SymbolDict *jb_symbol_dict(Jb *j, const u8 *d, size_t n, const Bm **in, int nin, const SymbolDict *previous, Tables *tables) {
    const u8 *end = d + n;
    if (n < 10) return NULL;
    int flags = k_be16(d);
    d += 2;
    Dict s = {0};
    s.huffman = flags & 1, s.aggregate = flags >> 1 & 1;
    s.template = flags >> 10 & 3, s.refine_template = flags >> 12 & 1;
    if (!s.huffman) {
        int k = s.template ? 2 : 8;
        if (end - d < k) return NULL;
        memcpy(s.at, d, (size_t)k), d += k;
    }
    if (s.aggregate && !s.refine_template) {
        if (end - d < 4) return NULL;
        memcpy(s.refine_at, d, 4), d += 4;
    }
    if (end - d < 8) return NULL;
    s.nexport = k_be32(d), s.nnew = k_be32(d + 4), d += 8;
    if (s.nnew > MAX_SYMBOLS || nin > MAX_SYMBOLS || s.nexport > (u32)nin + s.nnew) return NULL;
    s.nin = nin;
    int all = nin + (int)s.nnew;
    s.sym = jb_alloc(j, ((size_t)all + 1) * sizeof(*s.sym));
    s.cx = jb_alloc(j, sizeof(*s.cx));
    s.generic = jb_alloc(j, GENERIC_CONTEXTS);
    s.refine = jb_alloc(j, REFINE_CONTEXTS);
    SymbolDict *o = jb_alloc(j, sizeof(*o));
    if (!s.sym || !s.cx || !s.generic || !s.refine || !o) return NULL;
    if (nin) memcpy(s.sym, in, (size_t)nin * sizeof(*in));
    if ((flags & 0x100) && previous && previous->generic) {
        memcpy(s.generic, previous->generic, GENERIC_CONTEXTS);
        memcpy(s.refine, previous->refine, REFINE_CONTEXTS);
    }
    if (s.huffman) {
        BitReader r = {d, end, 0, 0};
        s.r = r;
        s.dh = pick(j, tables, flags >> 2 & 3, 3, 4, 5, 0);
        s.dw = pick(j, tables, flags >> 4 & 3, 3, 2, 3, 0);
        s.size = pick(j, tables, flags >> 6 & 1, 1, 1, 0, 0);
        s.instances = pick(j, tables, flags >> 7 & 1, 1, 1, 0, 0);
        if (!s.dh || !s.dw || !s.size || !s.instances) return NULL;
    } else mq_init(&s.m, d, (size_t)(end - d));

    if (s.aggregate) { /* the fixed parameters of table 17 */
        Text *t = &s.text;
        t->huffman = s.huffman, t->refine = 1, t->corner = TOP_LEFT;
        t->template = s.refine_template;
        memcpy(t->at, s.refine_at, 4);
        t->sym = s.sym;
        t->id_len = jb_log2_ceil((u32)all);
        if (s.huffman && !t->id_len) t->id_len = 1;
        t->m = &s.m, t->r = &s.r;
        t->refine_cx = s.refine;
        if (!(t->cx = jb_alloc(j, sizeof(*t->cx))) || !(t->cx->id = jb_alloc(j, (size_t)2 << t->id_len))) return NULL;
        if (s.huffman) {
            t->fs = huff_standard(j, 6), t->ds = huff_standard(j, 8), t->dt = huff_standard(j, 11);
            t->rdw = t->rdh = t->rdx = t->rdy = huff_standard(j, 15);
            t->rsize = huff_standard(j, 1);
            if (!t->fs || !t->ds || !t->dt || !t->rdw || !t->rsize) return NULL;
        }
    }
    read_symbols(j, &s);

    /* What to export: alternating runs of skipped and exported symbols. */
    if (!(o->sym = jb_alloc(j, ((size_t)s.nexport + 1) * sizeof(*o->sym)))) return NULL;
    const Huff *runs = s.huffman ? huff_standard(j, 1) : NULL;
    int on = 0, stuck = 0;
    for (i64 i = 0; i < all && (!s.huffman || runs) && s.done == (int)s.nnew; on ^= 1) {
        i64 run = dict_value(&s, runs, &s.cx->ex);
        if (!sane(run) || run < 0 || run > all - i || (stuck = run ? 0 : stuck + 1) > 4) break;
        for (; run--; i++)
            if (on && o->n < (int)s.nexport) o->sym[o->n++] = s.sym[i];
    }
    if (s.done < (int)s.nnew) /* damaged: the new symbols are what is usually exported */
        for (int i = nin + (int)s.nnew - (int)s.nexport; i < all; i++) o->sym[o->n++] = i < 0 ? NULL : s.sym[i];
    if (flags & 0x200) o->generic = s.generic, o->refine = s.refine;
    return o;
}
