/*
 * WOFF 2.0: rebuilds the sfnt it wraps. Everything is one Brotli stream, with
 * the outlines, and at times the widths, taken apart so that they pack better.
 * Hinting programs of glyphs are dropped, since nothing here runs them.
 */
#include "sfnt.h"

#include "kit/io.h"

#define MAX_UNPACKED ((size_t)128 << 20)

typedef struct Cursor {
    const u8 *p, *end;
    int bad;
} Cursor;

static const u8 *skip(Cursor *c, size_t n) {
    static const u8 zeros[16];
    if (n > (size_t)(c->end - c->p)) {
        c->bad = 1;
        c->p = c->end;
        return n <= sizeof(zeros) ? zeros : NULL;
    }
    c->p += n;
    return c->p - n;
}
static int get8(Cursor *c) { return *skip(c, 1); }
static int get16(Cursor *c) { return k_be16(skip(c, 2)); }
static u32 get32(Cursor *c) { return k_be32(skip(c, 4)); }

static int get_255(Cursor *c) { /* 255UInt16 */
    int v = get8(c);
    if (v == 253) return get16(c);
    if (v == 254) return get8(c) + 506;
    if (v == 255) return get8(c) + 253;
    return v;
}

static u32 get_base128(Cursor *c) {
    u32 v = 0;
    for (int i = 0; i < 5; i++) {
        int b = get8(c);
        if ((!i && b == 0x80) || v >> 25) break;
        v = v << 7 | (u32)(b & 127);
        if (!(b & 128)) return v;
    }
    c->bad = 1;
    return 0;
}

static void put16(KBuf *b, int v) {
    k_buf_byte(b, (u8)(v >> 8));
    k_buf_byte(b, (u8)v);
}
static void put32(KBuf *b, u32 v) {
    put16(b, (int)(v >> 16));
    put16(b, (int)(v & 0xFFFF));
}
static void set32(u8 *p, u32 v) {
    for (int k = 0; k < 4; k++) p[k] = (u8)(v >> (24 - 8 * k));
}

typedef struct Table {
    u8 tag[4];
    int changed;       /* stored in its transformed form */
    size_t at, len;    /* in the unpacked stream */
    size_t to, size;   /* in the font being written */
    int glyphs;        /* glyf: how many, and where each one starts */
    int16_t *xmin;
} Table;

typedef struct Woff2 {
    Table *t;
    int n;
    const u8 *raw;
    KBuf out;
} Woff2;

static int is(const Table *t, const char *tag) { return !memcmp(t->tag, tag, 4); }

/* ---- glyf and loca ---------------------------------------------------------------- */

typedef struct Glyphs {
    Cursor contours, points, flags, coords, parts, boxes;
    const u8 *box_bits, *overlap;
    int n;
    int *x, *y; /* of the glyph in hand */
    int cap;
} Glyphs;

static int sign(int positive, int v) { return positive & 1 ? v : -v; }

static void read_point(Cursor *c, int flag, int *dx, int *dy) {
    int f = flag & 127;
    if (f < 10) {
        *dx = 0;
        *dy = sign(f, ((f & 14) << 7) + get8(c));
    } else if (f < 20) {
        *dx = sign(f, (((f - 10) & 14) << 7) + get8(c));
        *dy = 0;
    } else if (f < 84) {
        int b = f - 20, v = get8(c);
        *dx = sign(f, 1 + (b & 0x30) + (v >> 4));
        *dy = sign(f >> 1, 1 + ((b & 12) << 2) + (v & 15));
    } else if (f < 120) {
        int b = f - 84;
        *dx = sign(f, 1 + (b / 12 << 8) + get8(c));
        *dy = sign(f >> 1, 1 + ((b % 12 >> 2) << 8) + get8(c));
    } else if (f < 124) {
        int a = get8(c), b = get8(c);
        *dx = sign(f, (a << 4) + (b >> 4));
        *dy = sign(f >> 1, ((b & 15) << 8) + get8(c));
    } else {
        *dx = sign(f, get16(c));
        *dy = sign(f >> 1, get16(c));
    }
}

static void put_axis(KBuf *b, const int *v, int n) {
    for (int i = 0, last = 0; i < n; last = v[i++]) {
        int d = v[i] - last;
        if (d >= -255 && d <= 255) {
            if (d) k_buf_byte(b, (u8)(d < 0 ? -d : d));
        } else {
            put16(b, d);
        }
    }
}

static int axis_flag(int d, int is_short, int same) {
    if (!d) return same;
    return d >= -255 && d <= 255 ? is_short | (d > 0 ? same : 0) : 0;
}

/* Returns the left edge. */
static int simple(Glyphs *g, int contours, const u8 *box, int overlap, KBuf *out) {
    size_t head = out->len;
    int n = 0;
    k_buf_reserve(out, 12 + (size_t)contours * 2);
    put16(out, contours);
    out->len += 8;
    for (int i = 0; i < contours; i++) {
        n += get_255(&g->points);
        if (n > 65535 || g->points.bad) return g->points.bad = 1, 0;
        put16(out, n - 1);
    }
    put16(out, 0);
    if (n > g->cap) {
        g->cap = n + 256;
        g->x = k_realloc(g->x, (size_t)g->cap * sizeof(int));
        g->y = k_realloc(g->y, (size_t)g->cap * sizeof(int));
    }
    const u8 *flags = skip(&g->flags, (size_t)n);
    if (!flags || g->flags.bad) return g->flags.bad = 1, 0;
    int x = 0, y = 0, b[4] = {0, 0, 0, 0};
    for (int i = 0; i < n; i++) {
        int dx, dy;
        read_point(&g->coords, flags[i], &dx, &dy);
        x = (int16_t)(x + dx);
        y = (int16_t)(y + dy);
        k_buf_byte(out, (u8)((flags[i] >> 7 ? 0 : 1) | (!i && overlap ? 0x40 : 0) | axis_flag(x - (i ? g->x[i - 1] : 0), 2, 16) |
                             axis_flag(y - (i ? g->y[i - 1] : 0), 4, 32)));
        g->x[i] = x;
        g->y[i] = y;
        b[0] = i ? K_MIN(b[0], x) : x;
        b[1] = i ? K_MIN(b[1], y) : y;
        b[2] = i ? K_MAX(b[2], x) : x;
        b[3] = i ? K_MAX(b[3], y) : y;
    }
    put_axis(out, g->x, n);
    put_axis(out, g->y, n);
    get_255(&g->coords); /* length of its program */
    for (int k = 0; k < 4; k++) {
        int v = box ? (int16_t)k_be16(box + k * 2) : b[k];
        out->data[head + 2 + k * 2] = (u8)(v >> 8);
        out->data[head + 3 + k * 2] = (u8)v;
    }
    return (int16_t)k_be16(out->data + head + 2);
}

static void composite(Glyphs *g, const u8 *box, KBuf *out) {
    int flags, program = 0;
    put16(out, -1);
    k_buf_append(out, box, 8);
    do {
        flags = get16(&g->parts);
        program |= flags & 0x100;
        put16(out, flags & ~0x100);
        size_t n = 2 + (flags & 1 ? 4 : 2) + (flags & 8 ? 2 : flags & 0x40 ? 4 : flags & 0x80 ? 8 : 0);
        k_buf_append(out, skip(&g->parts, n), n);
    } while ((flags & 0x20) && !g->parts.bad);
    if (program) get_255(&g->coords);
}

static int unpack_glyf(Woff2 *w, Table *t, KBuf *loca) {
    Cursor c = {w->raw + t->at, w->raw + t->at + t->len, 0};
    Glyphs g;
    memset(&g, 0, sizeof(g));
    get16(&c);
    int options = get16(&c);
    g.n = get16(&c);
    get16(&c); /* the format loca had: here it is always the long one */
    u32 size[7];
    for (int i = 0; i < 7; i++) size[i] = get32(&c);
    Cursor *part[7] = {&g.contours, &g.points, &g.flags, &g.coords, &g.parts, &g.boxes, NULL};
    for (int i = 0; i < 7; i++) {
        const u8 *p = skip(&c, size[i]);
        if (!p || c.bad) return 0;
        if (part[i]) part[i]->p = p, part[i]->end = p + size[i];
    }
    if (options & 1) g.overlap = skip(&c, ((size_t)g.n + 7) / 8);
    g.box_bits = skip(&g.boxes, ((size_t)g.n + 31) / 32 * 4);
    if (!g.box_bits || g.boxes.bad || c.bad) return 0;

    size_t start = w->out.len;
    t->glyphs = g.n;
    t->xmin = k_alloc((size_t)g.n * sizeof(*t->xmin));
    int ok = 1;
    for (int i = 0; i < g.n && ok; i++) {
        put32(loca, (u32)(w->out.len - start));
        int contours = get16(&g.contours);
        const u8 *box = g.box_bits[i >> 3] >> (7 - (i & 7)) & 1 ? skip(&g.boxes, 8) : NULL;
        if (contours == 0xFFFF) {
            ok = box != NULL;
            if (ok) composite(&g, box, &w->out), t->xmin[i] = (int16_t)k_be16(box);
        } else if (contours) {
            t->xmin[i] = (int16_t)simple(&g, contours, box, g.overlap && g.overlap[i >> 3] >> (7 - (i & 7)) & 1, &w->out);
        }
        while (w->out.len & 3) k_buf_byte(&w->out, 0);
        ok = ok && !(g.contours.bad | g.points.bad | g.flags.bad | g.coords.bad | g.parts.bad | g.boxes.bad);
    }
    put32(loca, (u32)(w->out.len - start));
    k_free(g.x);
    k_free(g.y);
    return ok;
}

/* ---- hmtx -------------------------------------------------------------------------- */

static int unpack_hmtx(Woff2 *w, const Table *t, const Table *glyf, const Table *hhea) {
    Cursor c = {w->raw + t->at, w->raw + t->at + t->len, 0};
    if (!glyf || !glyf->xmin || !hhea || hhea->len < 36) return 0;
    int flags = get8(&c), n = glyf->glyphs, wide = k_be16(w->raw + hhea->at + 34);
    if (wide < 1 || wide > n) return 0;
    const u8 *adv = skip(&c, (size_t)wide * 2), *lsb = NULL, *rest = NULL;
    if (!(flags & 1)) lsb = skip(&c, (size_t)wide * 2);
    if (!(flags & 2)) rest = skip(&c, (size_t)(n - wide) * 2);
    if (c.bad) return 0;
    for (int i = 0; i < n; i++) {
        const u8 *b = i < wide ? lsb ? lsb + i * 2 : NULL : rest ? rest + (i - wide) * 2 : NULL;
        if (i < wide) k_buf_append(&w->out, adv + i * 2, 2);
        put16(&w->out, b ? k_be16(b) : glyf->xmin[i]);
    }
    return 1;
}

/* ---- the file ----------------------------------------------------------------------- */

static const char known[] =
    "cmapheadhheahmtxmaxpnameOS/2postcvt fpgmglyflocaprepCFF VORGEBDTEBLCgasphdmxkernLTSHPCLTVDMXvheavmtxBASEGDEFGPOS"
    "GSUBEBSCJSTFMATHCBDTCBLCCOLRCPALSVG sbixacntavarbdatblocbslncvarfdscfeatfmtxfvargvarhstyjustlcarmortmorxopbdprop"
    "trakZapfSilfGlatGlocFeatSill";

static int read_directory(Cursor *c, Woff2 *w, size_t *total) {
    for (int i = 0; i < w->n; i++) {
        Table *t = &w->t[i];
        int flags = get8(c), version = flags >> 6;
        memcpy(t->tag, (flags & 63) == 63 ? skip(c, 4) : (const u8 *)known + (flags & 63) * 4, 4);
        size_t len = get_base128(c);
        t->changed = is(t, "glyf") || is(t, "loca") ? version != 3 : version != 0;
        if (t->changed) len = get_base128(c);
        t->at = *total;
        t->len = len;
        *total += len;
        if (c->bad || *total > MAX_UNPACKED) return 0;
    }
    return 1;
}

static const Table *find(const Woff2 *w, const int *index, int n, const char *tag) {
    for (int i = 0; i < n; i++)
        if (is(&w->t[index[i]], tag)) return &w->t[index[i]];
    return NULL;
}

/* Writes the tables of one font that are not there yet, and then its directory. */
static int write_font(Woff2 *w, size_t dir, u32 flavor, const int *index, int n) {
    KBuf *o = &w->out;
    const Table *glyf = find(w, index, n, "glyf"), *hhea = find(w, index, n, "hhea");
    int order[2] = {1, 0}; /* the widths may need the outlines */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) {
            Table *t = &w->t[index[i]];
            if (t->to || is(t, "hmtx") == order[pass]) continue;
            if (is(t, "loca") && t->changed) continue; /* comes with glyf */
            t->to = o->len;
            if (!t->changed) {
                k_buf_append(o, w->raw + t->at, t->len);
            } else if (is(t, "glyf")) {
                KBuf loca = {0};
                int ok = unpack_glyf(w, t, &loca);
                t->size = o->len - t->to;
                for (int k = 0; k < n && ok; k++) {
                    Table *l = &w->t[index[k]];
                    if (!is(l, "loca") || !l->changed || l->to) continue;
                    l->to = o->len;
                    l->size = loca.len;
                    k_buf_append(o, loca.data, loca.len);
                }
                k_buf_free(&loca);
                if (!ok) return 0;
                continue;
            } else if (!is(t, "hmtx") || !unpack_hmtx(w, t, glyf, hhea)) {
                return 0;
            }
            t->size = o->len - t->to;
            while (o->len & 3) k_buf_byte(o, 0);
        }
    }
    const Table *head = find(w, index, n, "head");
    if (head && glyf && glyf->changed && head->size >= 52) o->data[head->to + 50] = 0, o->data[head->to + 51] = 1;
    u8 *d = o->data + dir;
    set32(d, flavor);
    d[4] = (u8)(n >> 8);
    d[5] = (u8)n;
    for (int i = 0; i < n; i++) {
        const Table *t = &w->t[index[i]];
        u8 *r = d + 12 + i * 16;
        memcpy(r, t->tag, 4);
        set32(r + 8, (u32)t->to);
        set32(r + 12, (u32)t->size);
    }
    return 1;
}

static void add_space(KBuf *b, size_t n) {
    k_buf_reserve(b, n);
    memset(b->data + b->len, 0, n);
    b->len += n;
}

static int write_all(Woff2 *w, Cursor *c, u32 flavor) {
    int all = flavor == 0x74746366 /* ttcf */, fonts = 1, ok = 1, *index = NULL;
    Cursor at = *c;
    if (all) {
        get32(&at);
        fonts = get_255(&at);
        k_buf_append(&w->out, "ttcf\0\1\0", 8);
        put32(&w->out, (u32)fonts);
        add_space(&w->out, (size_t)fonts * 4);
    } else {
        index = k_alloc((size_t)w->n * sizeof(int));
        for (int i = 0; i < w->n; i++) index[i] = i;
    }
    for (int f = 0; f < fonts && ok; f++) {
        int n = w->n;
        if (all) {
            n = get_255(&at);
            flavor = get32(&at);
            if (at.bad || n > at.end - at.p) return 0;
            index = k_alloc((size_t)n * sizeof(int));
            for (int i = 0; i < n; i++) {
                index[i] = get_255(&at);
                if (index[i] >= w->n) ok = 0;
            }
            set32(w->out.data + 12 + f * 4, (u32)w->out.len);
        }
        size_t dir = w->out.len;
        add_space(&w->out, 12 + (size_t)n * 16);
        ok = ok && !at.bad && write_font(w, dir, flavor, index, n) && w->out.len < 4 * MAX_UNPACKED;
        k_free(index);
    }
    *c = at;
    return ok && fonts > 0;
}

static u8 *unpack(const u8 *d, size_t n, size_t *size) {
    if (n < 48) return NULL;
    Cursor c = {d + 48, d + n, 0};
    Woff2 w;
    KBuf raw = {0};
    size_t total = 0, packed = k_be32(d + 20);
    memset(&w, 0, sizeof(w));
    w.n = k_be16(d + 12);
    if (!w.n || (size_t)w.n * 2 > n) return NULL;
    w.t = k_alloc((size_t)w.n * sizeof(*w.t));
    int ok = read_directory(&c, &w, &total) && total > 0;
    if (ok) {
        Cursor stream = c;
        if (k_be32(d + 4) == 0x74746366) { /* its directory of fonts comes before the data */
            get32(&stream);
            for (int f = get_255(&stream); f-- > 0 && !stream.bad;) {
                int k = get_255(&stream);
                get32(&stream);
                while (k-- > 0 && !stream.bad) get_255(&stream);
            }
        }
        size_t left = (size_t)(stream.end - stream.p);
        ok = !stream.bad && k_brotli(stream.p, K_MIN(packed, left), &raw, total) && raw.len == total;
        w.raw = raw.data;
        ok = ok && write_all(&w, &c, k_be32(d + 4));
    }
    for (int i = 0; i < w.n; i++) k_free(w.t[i].xmin);
    k_free(w.t);
    k_buf_free(&raw);
    if (!ok) {
        k_buf_free(&w.out);
        return NULL;
    }
    *size = w.out.len;
    return w.out.data;
}

void k_font_use_woff2(void) { k_woff2_unpack = unpack; }