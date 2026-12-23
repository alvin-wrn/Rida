/*
 * Checks of the DjVu plugin through its public table, with documents made here:
 * a small ZP encoder and, on top of it, just enough of JB2, BZZ and IW44 to
 * cover what the format allows. Only the state table is shared with the plugin.
 */
#include "../plugins/formats/djvu/src/zp.c"
#include "kit/io.h"
#include "rida/format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

static int checks, failures;
#define CHECK(x) check(!!(x), __LINE__, #x)

static void check(int ok, int line, const char *what) {
    checks++;
    if (!ok) failures++, printf("FAIL djvu_test.c:%d  %s\n", line, what);
}

static u32 seed = 2463534242u;
static u32 rnd(void) {
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return seed;
}

static void w_be(KBuf *b, u32 v, int bytes) {
    while (bytes--) k_buf_byte(b, (u8)(v >> (8 * bytes)));
}

/* ---- ZP encoder ---------------------------------------------------------- */

/* The decoder compares a number with a split and rescales. Here the additions
 * it will make are taken away, each at its place among the bits, and carries
 * are settled at the end. Wasteful of memory, but plainly right. */
typedef struct Zen {
    i64 *digit;
    int ndigit, cdigit;
    u32 a;
    int shifts;
} Zen;

static void z_add(Zen *z, i64 v) {
    int at = z->shifts + 15;
    while (z->ndigit <= at) K_PUSH(z->digit, z->ndigit, z->cdigit, 0);
    z->digit[at] += v;
}

static void z_shift(Zen *z) {
    z->a = z->a << 1 & 0xFFFF;
    z->shifts++;
    z_add(z, 0x10000);
}

static void z_unlikely(Zen *z, u32 split) {
    z_add(z, -(i64)(0x10000 - split));
    z->a += 0x10000 - split;
    while (z->a & 0x8000) z_shift(z);
}

static void z_put(Zen *z, ZpCtx *ctx, int bit) {
    const ZpState *s = &zp_states[*ctx];
    u32 split = z->a + s->p;
    if (split >= 0x8000) split = K_MIN(split, 0x6000 + ((split + z->a) >> 2));
    if (bit != (*ctx & 1)) {
        *ctx = s->down;
        z_unlikely(z, split);
        return;
    }
    if (split < 0x8000) {
        z->a = split;
        return;
    }
    if (z->a >= s->m) *ctx = s->up;
    z->a = split;
    z_shift(z);
}

static void z_raw(Zen *z, int bit, u32 split) {
    if (bit) z_unlikely(z, split);
    else z->a = split, z_shift(z);
}
static void z_bit(Zen *z, int bit) { z_raw(z, bit, 0x8000 + (z->a >> 1)); }

static void z_end(Zen *z, KBuf *out) {
    z_add(z, 0xFFFF);
    while (z->ndigit & 7) K_PUSH(z->digit, z->ndigit, z->cdigit, 1); /* ones, as the decoder supposes */
    i64 carry = 0;
    size_t from = out->len;
    for (int i = z->ndigit - 1; i >= 0; i--) {
        i64 v = z->digit[i] + carry;
        z->digit[i] = v & 1;
        carry = (v - (v & 1)) / 2;
    }
    CHECK(carry == 0);
    for (int i = 0; i < z->ndigit; i++) {
        if (!(i & 7)) k_buf_byte(out, 0);
        out->data[out->len - 1] |= (u8)(z->digit[i] << (7 - (i & 7)));
    }
    while (out->len > from + 2 && out->data[out->len - 1] == 0xFF) out->len--;
    k_free(z->digit);
}

/* ---- BZZ ----------------------------------------------------------------- */

static const u8 *sort_text;
static int sort_len;
static int by_suffix(const void *a, const void *b) {
    int i = *(const int *)a, j = *(const int *)b, n = sort_len - K_MAX(i, j);
    int c = memcmp(sort_text + i, sort_text + j, (size_t)n);
    return c ? c : j - i; /* the shorter one ends in the marker, which goes first */
}

static void bzz(KBuf *out, const u8 *d, int n, int speed) {
    Zen z = {0};
    ZpCtx ctx[300] = {0};
    int *at = k_alloc((size_t)(n + 1) * sizeof(int)), rank = 3;
    u8 order[256];
    u32 freq[4] = {0}, add = 4;
    for (int i = 0; i <= n; i++) at[i] = i;
    sort_text = d, sort_len = n;
    qsort(at, (size_t)n + 1, sizeof(int), by_suffix);
    for (int i = 23; i >= 0; i--) z_bit(&z, (n + 1) >> i & 1);
    z_bit(&z, speed > 0);
    if (speed) z_bit(&z, speed - 1);
    for (int i = 0; i < 256; i++) order[i] = (u8)i;
    for (int i = 0; i <= n; i++) {
        int c = at[i] ? d[at[i] - 1] : -1, group = K_MIN(rank, 2);
        for (rank = 0; rank < 256 && order[rank] != c;) rank++;
        z_put(&z, &ctx[group], rank == 0);
        if (rank) {
            z_put(&z, &ctx[3 + group], rank == 1);
            ZpCtx *q = ctx + 6;
            for (int k = 1; rank > 1 && k < 8; q += 1 << k++) {
                int here = rank < 2 << k;
                z_put(&z, q, here);
                if (!here) continue;
                for (int b = k - 1, v = 1; b >= 0; b--) {
                    int bit = rank >> b & 1;
                    z_put(&z, &q[v], bit);
                    v = v << 1 | bit;
                }
                break;
            }
        }
        if (rank == 256) continue;
        add += add >> speed;
        if (add > 0x10000000) {
            add >>= 24;
            for (int k = 0; k < 4; k++) freq[k] >>= 24;
        }
        u32 f = add + (rank < 4 ? freq[rank] : 0);
        int k = rank;
        for (; k >= 4; k--) order[k] = order[k - 1];
        for (; k > 0 && f >= freq[k - 1]; k--) order[k] = order[k - 1], freq[k] = freq[k - 1];
        order[k] = (u8)c, freq[k] = f;
    }
    for (int i = 0; i < 24; i++) z_bit(&z, 0);
    z_end(&z, out);
    k_free(at);
}

/* ---- JB2 ----------------------------------------------------------------- */

typedef struct Glyph { int w, h; u8 px[24][24]; } Glyph; /* top row first */

/* With ink on every side, so that its box is its size. */
static Glyph glyph(int w, int h) {
    Glyph g = {w, h, {{0}}};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) g.px[y][x] = rnd() % 3 > 0;
    g.px[0][1] = g.px[h - 1][2] = g.px[1][0] = g.px[2][w - 1] = 1;
    return g;
}
static int ink(const Glyph *g, int x, int y) { return x >= 0 && y >= 0 && x < g->w && y < g->h && g->px[y][x]; }

typedef struct Tree { int root; } Tree;
typedef struct Sheet { int w, h; u8 *ink; } Sheet; /* 0, or 1 + the number of the stamp */
typedef struct Jen {
    Zen z;
    struct { int child[2]; ZpCtx ctx; } *cell;
    int ncell, ccell;
    struct { Tree comment_byte, comment_len, record, match, ax, ay, sx, sy, image, inherited, xc, xl, yc, yl, rw, rh; } n;
    ZpCtx flag, offset, direct[1024], cross[2048];
    int last_right, last_bottom, row_left, row_bottom, recent[3], recent_at;
    Glyph library[16];
    int nlibrary, stamps;
    Sheet *sheet;
} Jen;

static void j_num(Jen *s, int low, int high, Tree *t, int v) {
    int *slot = &t->root, phase = 1, cutoff = 0, node = 0, side = 0;
    u32 range = 0xFFFFFFFF;
    while (range != 1) {
        if (!*slot) {
            if (!s->ncell) s->ncell = 1;
            int id = s->ncell++;
            K_GROW(s->cell, s->ncell, s->ccell);
            memset(&s->cell[id], 0, sizeof(*s->cell));
            if (node) s->cell[node].child[side] = id;
            else t->root = id;
            node = id;
        } else node = *slot;
        side = v >= cutoff;
        if (low < cutoff && high >= cutoff) z_put(&s->z, &s->cell[node].ctx, side);
        slot = &s->cell[node].child[side];
        if (phase == 1) {
            if (!side) {
                int l = low;
                low = -high - 1, high = -l - 1, v = -v - 1;
            }
            phase = 2, cutoff = 1;
        } else if (phase == 2 && side) cutoff = cutoff * 2 + 1;
        else if (phase == 2) {
            phase = 3, range = (u32)(cutoff + 1) / 2;
            cutoff = range == 1 ? 0 : cutoff - (int)range / 2;
        } else {
            range /= 2;
            cutoff += range == 1 ? 0 : side ? (int)range / 2 : -(int)range / 2;
        }
    }
}
#define BIG 262142
static void j_any(Jen *s, Tree *t, int v) { j_num(s, -BIG - 1, BIG, t, v); }
static void j_size(Jen *s, Tree *t, int v) { j_num(s, 0, BIG, t, v); }
static void j_record(Jen *s, int type) { j_num(s, 0, 11, &s->n.record, type); }

static void j_direct(Jen *s, const Glyph *g) {
    static const signed char at[10][2] = {{-1, 0}, {-2, 0}, {2, -1}, {1, -1}, {0, -1}, {-1, -1}, {-2, -1}, {1, -2}, {0, -2}, {-1, -2}};
    for (int y = 0; y < g->h; y++)
        for (int x = 0; x < g->w; x++) {
            int c = 0;
            for (int i = 0; i < 10; i++) c |= ink(g, x + at[i][0], y + at[i][1]) << i;
            z_put(&s->z, &s->direct[c], g->px[y][x]);
        }
}

static void j_refined(Jen *s, const Glyph *g, const Glyph *r) {
    int dx = (r->w + 1) / 2 - (g->w + 1) / 2, dy = r->h - 1 - (g->h - 1 + (r->h + 1) / 2 - (g->h + 1) / 2);
    for (int y = 0; y < g->h; y++)
        for (int x = 0; x < g->w; x++) {
            int u = x + dx, v = y + dy;
            int c = ink(g, x - 1, y - 1) << 10 | ink(g, x, y - 1) << 9 | ink(g, x + 1, y - 1) << 8 | ink(g, x - 1, y) << 7;
            c |= ink(r, u, v - 1) << 6 | ink(r, u - 1, v) << 5 | ink(r, u, v) << 4 | ink(r, u + 1, v) << 3;
            c |= ink(r, u - 1, v + 1) << 2 | ink(r, u, v + 1) << 1 | ink(r, u + 1, v + 1);
            z_put(&s->z, &s->cross[c], g->px[y][x]);
        }
}

static void paint(Jen *s, const Glyph *g, int x, int bottom) {
    Sheet *p = s->sheet;
    s->stamps++;
    for (int v = 0; v < g->h; v++)
        for (int u = 0; u < g->w; u++) {
            int px = x + u, py = p->h - bottom - g->h + v;
            if (g->px[v][u] && px >= 0 && py >= 0 && px < p->w && py < p->h) p->ink[py * p->w + px] = (u8)s->stamps;
        }
}

static void j_place(Jen *s, const Glyph *g, int x, int y, int new_line) {
    int left = x + 1, bottom = y + 1;
    z_put(&s->z, &s->offset, new_line);
    if (new_line) {
        j_any(s, &s->n.xl, left - s->row_left);
        j_any(s, &s->n.yl, bottom + g->h - 1 - s->row_bottom);
        s->row_left = left, s->row_bottom = s->last_bottom = bottom;
        s->recent[0] = s->recent[1] = s->recent[2] = bottom, s->recent_at = 0;
    } else {
        j_any(s, &s->n.xc, left - s->last_right);
        j_any(s, &s->n.yc, bottom - s->last_bottom);
        s->recent_at = (s->recent_at + 1) % 3;
        s->recent[s->recent_at] = bottom;
        int a = s->recent[0], b = s->recent[1], c = s->recent[2];
        s->last_bottom = a + b + c - K_MAX(a, K_MAX(b, c)) - K_MIN(a, K_MIN(b, c));
    }
    s->last_right = left + g->w - 1;
    paint(s, g, x, y);
}

enum { NEW = 1, NEW_LIBRARY, NEW_IMAGE, REFINE, REFINE_LIBRARY, REFINE_IMAGE, COPY, NON_MARK, RESET, COMMENT, END };

static void j_new(Jen *s, int type, Glyph g, int x, int y, int new_line) {
    j_record(s, type);
    j_size(s, &s->n.sx, g.w), j_size(s, &s->n.sy, g.h);
    j_direct(s, &g);
    if (type == NON_MARK) {
        j_num(s, 1, s->sheet->w, &s->n.ax, x + 1), j_num(s, 1, s->sheet->h, &s->n.ay, y + g.h);
        paint(s, &g, x, y);
    } else if (type != NEW_LIBRARY) j_place(s, &g, x, y, new_line);
    if (type == NEW || type == NEW_LIBRARY) s->library[s->nlibrary++] = g;
}

static void j_refine(Jen *s, int type, Glyph g, int which, int x, int y, int new_line) {
    const Glyph *r = &s->library[which];
    j_record(s, type);
    j_num(s, 0, s->nlibrary - 1, &s->n.match, which);
    j_any(s, &s->n.rw, g.w - r->w), j_any(s, &s->n.rh, g.h - r->h);
    j_refined(s, &g, r);
    if (type != REFINE_LIBRARY) j_place(s, &g, x, y, new_line);
    if (type != REFINE_IMAGE) s->library[s->nlibrary++] = g;
}

static void j_copy(Jen *s, int which, int x, int y, int new_line) {
    j_record(s, COPY);
    j_num(s, 0, s->nlibrary - 1, &s->n.match, which);
    j_place(s, &s->library[which], x, y, new_line);
}

static void j_reset(Jen *s) {
    j_record(s, RESET);
    s->ncell = 0;
    memset(&s->n, 0, sizeof(s->n));
}

static void j_comment(Jen *s, const char *text) {
    j_record(s, COMMENT);
    j_size(s, &s->n.comment_len, (int)strlen(text));
    for (; *text; text++) j_num(s, 0, 255, &s->n.comment_byte, *text);
}

static void j_start(Jen *s, Sheet *sheet, const Jen *dict) {
    memset(s, 0, sizeof(*s));
    s->sheet = sheet;
    if (dict) {
        j_record(s, RESET);
        j_size(s, &s->n.inherited, dict->nlibrary);
        memcpy(s->library, dict->library, sizeof(s->library));
        s->nlibrary = dict->nlibrary;
    }
    j_record(s, 0);
    j_size(s, &s->n.image, sheet ? sheet->w : 0), j_size(s, &s->n.image, sheet ? sheet->h : 0);
    z_put(&s->z, &s->flag, 0);
    int h = sheet ? sheet->h : 0;
    s->row_bottom = s->last_bottom = s->recent[0] = s->recent[1] = s->recent[2] = h;
}

static KBuf j_end(Jen *s) {
    KBuf out = {0};
    j_record(s, END);
    z_end(&s->z, &out);
    k_free(s->cell);
    return out;
}

/* ---- documents ----------------------------------------------------------- */

static void chunk(KBuf *f, const char *id, const void *d, size_t n) {
    k_buf_append(f, id, 4), w_be(f, (u32)n, 4), k_buf_append(f, d, n);
    if (n & 1) k_buf_byte(f, 0);
}
static void chunk_z(KBuf *f, const char *id, const KBuf *d) {
    static int speed;
    KBuf z = {0};
    bzz(&z, d->data, (int)d->len, speed++ % 3);
    chunk(f, id, z.data, z.len);
    k_buf_free(&z);
}
static void info(KBuf *f, int w, int h, int dpi, int flags) {
    KBuf d = {0};
    w_be(&d, (u32)w, 2), w_be(&d, (u32)h, 2);
    k_buf_byte(&d, 26), k_buf_byte(&d, 0), k_buf_byte(&d, (u8)dpi), k_buf_byte(&d, (u8)(dpi >> 8));
    k_buf_byte(&d, 22), k_buf_byte(&d, (u8)flags);
    chunk(f, "INFO", d.data, d.len);
    k_buf_free(&d);
}
static void zone(KBuf *f, int type, int x, int y, int w, int h, int at, int len, int children) {
    k_buf_byte(f, (u8)type);
    int v[5] = {x, y, w, h, at};
    for (int i = 0; i < 5; i++) w_be(f, (u32)(v[i] + 0x8000), 2);
    w_be(f, (u32)len, 3), w_be(f, (u32)children, 3);
}
static void bookmark(KBuf *f, int children, const char *title, const char *url) {
    k_buf_byte(f, (u8)children);
    w_be(f, (u32)strlen(title), 3), k_buf_append(f, title, strlen(title));
    w_be(f, (u32)strlen(url), 3), k_buf_append(f, url, strlen(url));
}

/* A 32x32 grey picture whose only coefficient is the mean: 39 everywhere. */
static KBuf grey(void) {
    KBuf f = {0};
    Zen z = {0};
    ZpCtx fresh = 0, start[16] = {0};
    static const u8 head[9] = {0, 21, 0x81, 2, 0, 32, 0, 32, 0};
    k_buf_append(&f, head, 9);
    z_put(&z, &fresh, 0), z_put(&z, &fresh, 0), z_put(&z, &fresh, 1);
    z_put(&z, &start[7], 1), z_raw(&z, 0, 0x8000 + (z.a * 3 >> 3));
    for (int i = 0; i < 11; i++) z_put(&z, &start[0], 0);
    z_end(&z, &f);
    return f;
}

#define PAGES 5
#define PARTS (PAGES + 2)
static const char *const part_names[PARTS] = {"dict.iff", "notes.iff", "p1.djvu", "p2.djvu", "p3.djvu", "p4.djvu", "p5.djvu"};
static KBuf part[PARTS]; /* contents of each FORM, its type included */
static Sheet sheet1 = {120, 90, NULL}, sheet2 = {96, 96, NULL};
static int stamps2;

static void make_parts(void) {
    static Jen dict, j;
    KBuf t = {0}, b;
    char text[100];

    /* Shapes shared by the pages. */
    k_buf_append(&part[0], "DJVI", 4);
    j_start(&dict, NULL, NULL);
    j_new(&dict, NEW_LIBRARY, glyph(9, 12), 0, 0, 0);
    j_new(&dict, NEW_LIBRARY, glyph(7, 7), 0, 0, 0);
    j_refine(&dict, REFINE_LIBRARY, glyph(10, 13), 0, 0, 0, 0);
    b = j_end(&dict);
    chunk(&part[0], "Djbz", b.data, b.len), k_buf_free(&b);

    k_buf_append(&part[1], "DJVI", 4);
    static const char notes[] = "(metadata (Title \"A \\\"small\\\" book\") (author \"Nobody\\303\\251\"))";
    chunk(&part[1], "ANTa", notes, sizeof(notes) - 1);

    /* 1: every kind of record, hidden text and links. */
    k_buf_append(&part[2], "DJVU", 4);
    info(&part[2], sheet1.w, sheet1.h, 96, 1);
    chunk(&part[2], "INCL", "dict.iff", 8);
    sheet1.ink = k_alloc((size_t)(sheet1.w * sheet1.h));
    j_start(&j, &sheet1, &dict);
    j_comment(&j, "hello");
    j_copy(&j, 0, 5, 70, 1), j_copy(&j, 1, 16, 68, 0), j_copy(&j, 2, 30, 71, 0), j_copy(&j, 1, 45, 70, 0);
    j_new(&j, NEW, glyph(17, 14), 4, 40, 1);
    j_new(&j, NEW_IMAGE, glyph(8, 9), 25, 41, 0);
    j_refine(&j, REFINE, glyph(16, 15), 3, 40, 39, 0);
    j_refine(&j, REFINE_IMAGE, glyph(10, 11), 0, 60, 40, 0);
    j_reset(&j);
    j_copy(&j, 4, -6, 10, 1), j_copy(&j, 3, 110, -5, 0); /* these stick out */
    j_new(&j, NON_MARK, glyph(20, 6), 50, 12, 0);
    b = j_end(&j);
    chunk(&part[2], "Sjbz", b.data, b.len), k_buf_free(&b);
    static const char words[] = "One two\nthree ";
    w_be(&t, sizeof(words) - 1, 3), k_buf_append(&t, words, sizeof(words) - 1), k_buf_byte(&t, 1);
    zone(&t, 1, 0, 0, 120, 90, 0, 14, 2);
    zone(&t, 5, 5, 8, 100, 12, 0, 8, 2); /* 8 below the top: y = 70 */
    zone(&t, 6, 0, 0, 30, 12, 0, 4, 0);
    zone(&t, 6, 10, 1, 25, 11, 0, 3, 1);
    zone(&t, 7, 0, 0, 5, 11, 0, 1, 0);
    zone(&t, 5, 0, 20, 60, 10, 0, 6, 0); /* 20 below the previous line: y = 40 */
    chunk_z(&part[2], "TXTz", &t);
    t.len = 0;
    static const char links[] = "(background #FFFFFF) (maparea \"#p3.djvu\" \"\" (rect 10 20 30 5) (none))\n"
                                "(maparea (url \"http://example.test/\" \"_top\") \"\" (poly 5 5 25 9 15 30))"
                                "(maparea \"#+1\" \"\" (oval 1 1 2 2)) (maparea \"#nowhere\" \"\" (rect 1 1 2 2))";
    k_buf_append(&t, links, sizeof(links) - 1);
    chunk_z(&part[2], "ANTz", &t);

    /* 2: colours over a picture. */
    k_buf_append(&part[3], "DJVU", 4);
    info(&part[3], sheet2.w, sheet2.h, 96, 1);
    chunk(&part[3], "INCL", "dict.iff", 8);
    sheet2.ink = k_alloc((size_t)(sheet2.w * sheet2.h));
    j_start(&j, &sheet2, &dict);
    for (int i = 0; i < 12; i++) j_copy(&j, i % 3, 4 + i % 4 * 20, 70 - i / 4 * 25, i % 4 == 0);
    stamps2 = j.stamps;
    b = j_end(&j);
    chunk(&part[3], "Sjbz", b.data, b.len), k_buf_free(&b);
    static const u8 palette[] = {0x80, 0, 3, 10, 20, 200, 30, 180, 40, 220, 60, 50, 0, 0, 12}; /* blue first */
    t.len = 0;
    for (int i = 0; i < stamps2; i++) w_be(&t, (u32)(i % 3), 2);
    k_buf_append(&b, palette, sizeof(palette));
    bzz(&b, t.data, (int)t.len, 0);
    chunk(&part[3], "FGbz", b.data, b.len), k_buf_free(&b);
    b = grey();
    chunk(&part[3], "BG44", b.data, b.len);

    /* 3: a fax, on a page that is turned. Columns 5 to 20 are black. */
    k_buf_append(&part[4], "DJVU", 4);
    info(&part[4], 32, 24, 96, 6);
    snprintf(text, sizeof(text), "0011100%s1", "0000010111"); /* horizontal, 5 white, 16 black; rest as above */
    KBuf bits = {0};
    k_buf_append(&bits, text, strlen(text));
    for (int i = 1; i < 24; i++) k_buf_append(&bits, "111", 3);
    k_buf_append(&bits, "000000000001000000000001", 24);
    KBuf fax = {0};
    k_buf_append(&fax, "MMR\0\0\x20\0\x18", 8);
    for (size_t i = 0; i < bits.len; i++) {
        if (!(i & 7)) k_buf_byte(&fax, 0);
        fax.data[fax.len - 1] |= (u8)((bits.data[i] - '0') << (7 - (i & 7)));
    }
    chunk(&part[4], "Smmr", fax.data, fax.len);

    /* 4: only a picture. 5: nothing at all. */
    k_buf_append(&part[5], "DJVU", 4);
    info(&part[5], 64, 64, 200, 1);
    chunk(&part[5], "BG44", b.data, b.len);
    k_buf_append(&part[6], "DJVU", 4);
    info(&part[6], 50, 40, 96, 1);
    k_buf_free(&b), k_buf_free(&t), k_buf_free(&bits), k_buf_free(&fax);
}

static KBuf whole(int bundled) {
    KBuf dir = {0}, body = {0}, nav = {0}, f = {0}, z = {0};
    u32 offset[PARTS];
    for (int i = 0; i < PARTS; i++) w_be(&dir, (u32)part[i].len + 8, 3);
    for (int i = 0; i < PARTS; i++) k_buf_byte(&dir, i == 0 ? 0 : i == 1 ? 3 : 1);
    for (int i = 0; i < PARTS; i++) k_buf_append(&dir, part_names[i], strlen(part_names[i]) + 1);
    bzz(&z, dir.data, (int)dir.len, 0);
    w_be(&nav, 4, 2);
    bookmark(&nav, 2, "Start", "#p1.djvu"), bookmark(&nav, 0, "Third", "#3"), bookmark(&nav, 0, "Away", "http://x.test/");
    bookmark(&nav, 0, "End", "#p5.djvu");
    for (int pass = 0; pass < 2; pass++) { /* the offsets are known once everything is written */
        f.len = body.len = 0;
        k_buf_byte(&body, (u8)(bundled << 7 | 1)), w_be(&body, PARTS, 2);
        for (int i = 0; bundled && i < PARTS; i++) w_be(&body, pass ? offset[i] : 0, 4);
        k_buf_append(&body, z.data, z.len);
        k_buf_append(&f, "AT&TFORM", 8), w_be(&f, 0, 4), k_buf_append(&f, "DJVM", 4);
        chunk(&f, "DIRM", body.data, body.len);
        KBuf q = {0};
        bzz(&q, nav.data, (int)nav.len, 1);
        chunk(&f, "NAVM", q.data, q.len);
        k_buf_free(&q);
        for (int i = 0; bundled && i < PARTS; i++) offset[i] = (u32)f.len, chunk(&f, "FORM", part[i].data, part[i].len);
    }
    for (int i = 0; i < 4; i++) f.data[8 + i] = (u8)((f.len - 12) >> (24 - 8 * i));
    k_buf_free(&dir), k_buf_free(&body), k_buf_free(&nav), k_buf_free(&z);
    return f;
}

/* ---- checks -------------------------------------------------------------- */

static const RidaFormat *djvu;
static wchar_t folder[MAX_PATH];

static const wchar_t *file(const wchar_t *name) {
    static wchar_t path[MAX_PATH + 40];
    _snwprintf(path, K_COUNT(path), L"%ls%ls", folder, name);
    return path;
}

static u32 *render(RidaDoc *d, int page, float scale, int x, int y, int w, int h) {
    u32 *px = k_alloc((size_t)(w * h) * 4);
    for (int i = 0; i < w * h; i++) px[i] = 0xFFFFFFFF;
    RidaTile t = {scale, x, y, w, h, px, w, NULL};
    if (djvu->render(d, page, &t) != RIDA_OK) k_free(px), px = NULL;
    return px;
}

static int near_to(double a, double b) { return a - b < 0.01 && b - a < 0.01; }

typedef struct Seen { int n; double sum; char text[200]; } Seen;
static int see_text(void *u, const RidaTextRun *r) {
    Seen *s = u;
    size_t n = strlen(s->text);
    snprintf(s->text + n, sizeof(s->text) - n, "%s@%g,%g,%g,%g%s", r->utf8, r->x, r->y, r->w, r->h, r->line_end ? ";" : " ");
    return 1;
}
static int see_link(void *u, const RidaLink *l) {
    Seen *s = u;
    size_t n = strlen(s->text);
    snprintf(s->text + n, sizeof(s->text) - n, "%d@%g,%g,%g,%g%s;", l->page, l->x, l->y, l->w, l->h, l->uri ? l->uri : "");
    return 1;
}
static int see_outline(void *u, const RidaOutlineItem *i) {
    Seen *s = u;
    size_t n = strlen(s->text);
    snprintf(s->text + n, sizeof(s->text) - n, "%d%s>%d;", i->level, i->title, i->page);
    return 1;
}

static void check_document(const wchar_t *path) {
    RidaDoc *d = NULL;
    RidaPageInfo pi;
    Seen s = {0};
    char meta[64];
    CHECK(djvu->open(NULL, path, NULL, NULL, &d) == RIDA_OK);
    if (!d) return;
    CHECK(djvu->page_count(d) == PAGES);
    CHECK(djvu->page_info(d, 0, &pi) == RIDA_OK && !pi.flags && near_to(pi.width, 120) && near_to(pi.height, 90));
    CHECK(djvu->page_info(d, 3, &pi) == RIDA_OK && pi.flags == RIDA_PAGE_ESTIMATED && near_to(pi.width, 120));
    CHECK(djvu->prepare_page(d, 3) == RIDA_OK && djvu->page_info(d, 3, &pi) == RIDA_OK && !pi.flags);
    CHECK(near_to(pi.width, 64 * 0.48) && near_to(pi.height, 64 * 0.48));

    u32 *px = render(d, 0, 1, 0, 0, 120, 90);
    int bad = 0;
    for (int i = 0; px && i < 120 * 90; i++) bad += px[i] != (sheet1.ink[i] ? 0xFF000000 : 0xFFFFFFFF);
    CHECK(px && !bad);
    u32 *cut = render(d, 0, 1, 31, 17, 40, 50); /* a piece is what the whole has there */
    for (int i = 0; px && cut && i < 40 * 50; i++) bad += cut[i] != px[(17 + i / 40) * 120 + 31 + i % 40];
    CHECK(cut && !bad);
    k_free(cut);
    cut = render(d, 0, 0.5f, 0, 0, 60, 45); /* halving averages the ink */
    for (int i = 0; cut && i < 60 * 45; i++) {
        int x = i % 60 * 2, y = i / 60 * 2, n = 0;
        for (int k = 0; k < 4; k++) n += !!sheet1.ink[(y + k / 2) * 120 + x + k % 2];
        bad += abs((int)(cut[i] & 255) - (255 - 255 * n / 4)) > 2;
    }
    CHECK(cut && !bad);
    k_free(px), k_free(cut);

    static const u32 inks[3] = {0xFFC8140A, 0xFF28B41E, 0xFF323CDC};
    px = render(d, 1, 1, 0, 0, 96, 96);
    for (int i = 0; px && i < 96 * 96; i++) bad += px[i] != (sheet2.ink[i] ? inks[(sheet2.ink[i] - 1) % 3] : 0xFF272727);
    CHECK(px && !bad);
    k_free(px);

    CHECK(djvu->prepare_page(d, 2) == RIDA_OK && djvu->page_info(d, 2, &pi) == RIDA_OK);
    CHECK(near_to(pi.width, 24) && near_to(pi.height, 32));
    px = render(d, 2, 1, 0, 0, 24, 32); /* a quarter turn: columns become rows, from the bottom */
    for (int i = 0; px && i < 24 * 32; i++) {
        int column = 31 - i / 24;
        bad += px[i] != (column >= 5 && column < 21 ? 0xFF000000 : 0xFFFFFFFF);
    }
    CHECK(px && !bad);
    k_free(px);
    px = render(d, 3, 1, 0, 0, 30, 30);
    for (int i = 0; px && i < 900; i++) bad += px[i] != 0xFF272727;
    CHECK(px && !bad);
    k_free(px);
    px = render(d, 4, 1, 0, 0, 50, 40);
    for (int i = 0; px && i < 2000; i++) bad += px[i] != 0xFFFFFFFF;
    CHECK(px && !bad);
    k_free(px);

    djvu->text(d, 0, see_text, &s);
    CHECK(!strcmp(s.text, "One@5,8,30,12 two@45,8,25,11;three@5,40,60,10;"));
    if (strcmp(s.text, "One@5,8,30,12 two@45,8,25,11;three@5,40,60,10;")) puts(s.text);
    s.text[0] = 0;
    djvu->links(d, 0, see_link, &s);
    CHECK(!strcmp(s.text, "2@10,65,30,5;-1@5,60,20,25http://example.test/;1@1,87,2,2;"));
    s.text[0] = 0;
    djvu->outline(d, see_outline, &s);
    CHECK(!strcmp(s.text, "0Start>0;1Third>2;1Away>-1;0End>4;"));
    CHECK(djvu->metadata(d, "title", meta, sizeof(meta)) == 14 && !strcmp(meta, "A \"small\" book"));
    CHECK(djvu->metadata(d, "author", meta, sizeof(meta)) == 8 && !strcmp(meta, "Nobody\xC3\xA9"));
    CHECK(djvu->metadata(d, "date", meta, sizeof(meta)) == 0);
    CHECK(djvu->render(d, 99, &(RidaTile){1, 0, 0, 1, 1, &(uint32_t){0}, 1, NULL}) != RIDA_OK);
    djvu->close(d);
}

static u64 use(RidaDoc *d) { /* everything there is to do with a document */
    u64 hash = 14695981039346656037u;
    char meta[64];
    Seen s = {0};
    for (int p = 0; p < K_MIN(djvu->page_count(d), 8); p++) {
        djvu->prepare_page(d, p);
        u32 *px = render(d, p, 0.7f, 3, 5, 64, 64);
        for (int i = 0; px && i < 64 * 64; i++) hash = (hash ^ px[i]) * 1099511628211u;
        k_free(px);
        s.text[0] = 0;
        djvu->text(d, p, see_text, &s);
        djvu->links(d, p, see_link, &s);
        for (char *c = s.text; *c; c++) hash = (hash ^ (u8)*c) * 1099511628211u;
    }
    djvu->outline(d, see_outline, &s);
    djvu->metadata(d, "title", meta, sizeof(meta));
    return hash;
}

static u64 thread_hash[6];
static RidaDoc *thread_doc;
static DWORD WINAPI worker(void *arg) {
    thread_hash[(size_t)arg] = use(thread_doc);
    return 0;
}

static void check_threads(const wchar_t *path) {
    HANDLE h[6];
    for (int round = 0; round < 10; round++) {
        if (djvu->open(NULL, path, NULL, NULL, &thread_doc) != RIDA_OK) return;
        for (size_t i = 0; i < 6; i++) h[i] = CreateThread(NULL, 0, worker, (void *)i, 0, NULL);
        WaitForMultipleObjects(6, h, TRUE, INFINITE);
        for (int i = 0; i < 6; i++) CloseHandle(h[i]);
        for (int i = 1; i < 6; i++) CHECK(thread_hash[i] == thread_hash[0]);
        djvu->close(thread_doc);
    }
}

static void fuzz(const KBuf *good, int rounds) {
    DWORD worst = 0;
    u8 *copy = k_alloc(good->len);
    int opened = 0;
    for (int i = 0; i < rounds; i++) {
        size_t n = i % 4 ? good->len : rnd() % good->len;
        memcpy(copy, good->data, good->len);
        for (int k = i % 4 ? 1 + (int)(rnd() % 6) : 0; k > 0; k--) copy[rnd() % n] = rnd() & 1 ? (u8)rnd() : 0xFF;
        const wchar_t *path = file(L"fuzz.djvu");
        if (!k_file_save(path, copy, n)) continue;
        DWORD t = GetTickCount();
        RidaDoc *d = NULL;
        if (djvu->open(NULL, path, NULL, NULL, &d) == RIDA_OK) opened++, use(d), djvu->close(d);
        worst = K_MAX(worst, GetTickCount() - t);
        DeleteFileW(path);
    }
    CHECK(opened > rounds / 2);
    CHECK(worst < 5000);
    printf("%d damaged files, %d opened, the slowest took %lu ms\n", rounds, opened, worst);
    k_free(copy);
}

int main(int argc, char **argv) {
    wchar_t dll[MAX_PATH];
    GetModuleFileNameW(NULL, dll, MAX_PATH);
    for (int i = 0; i < 2; i++) *wcsrchr(dll, L'\\') = 0;
    wcscat(dll, L"\\plugins\\djvu\\djvu.dll");
    HMODULE lib = LoadLibraryW(dll);
    RidaFormatEntry entry = lib ? (RidaFormatEntry)(void (*)(void))GetProcAddress(lib, RIDA_FORMAT_ENTRY_NAME) : NULL;
    if (!entry || !(djvu = entry(RIDA_FORMAT_ABI))) {
        puts("djvu.dll is missing: build it first");
        return 1;
    }
    CHECK(!entry(RIDA_FORMAT_ABI + 1));
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    _snwprintf(folder, K_COUNT(folder), L"%lsrida_djvu_test_%lu\\", temp, GetCurrentProcessId());
    CreateDirectoryW(folder, NULL);

    make_parts();
    KBuf a = whole(1), b = whole(0);
    k_file_save(file(L"book.djvu"), a.data, a.len);
    check_document(file(L"book.djvu"));
    check_threads(file(L"book.djvu"));

    /* The same with every part in a file of its own. */
    k_file_save(file(L"index.djvu"), b.data, b.len);
    for (int i = 0; i < PARTS; i++) {
        wchar_t name[32];
        KBuf f = {0};
        k_buf_append(&f, "AT&T", 4), chunk(&f, "FORM", part[i].data, part[i].len);
        _snwprintf(name, K_COUNT(name), L"%hs", part_names[i]);
        k_file_save(file(name), f.data, f.len);
        k_buf_free(&f);
    }
    check_document(file(L"index.djvu"));

    /* Without its directory the pages are found by walking the file. */
    RidaDoc *d = NULL;
    memcpy(a.data + 16, "XXXX", 4);
    k_file_save(file(L"book.djvu"), a.data, a.len);
    CHECK(djvu->open(NULL, file(L"book.djvu"), NULL, NULL, &d) == RIDA_OK && djvu->page_count(d) == PAGES);
    if (d) djvu->close(d);
    memcpy(a.data + 16, "DIRM", 4);
    CHECK(djvu->open(NULL, file(L"missing.djvu"), NULL, NULL, &d) == RIDA_ERR_IO);
    k_file_save(file(L"book.djvu"), "PK\3\4 not one of ours", 20);
    CHECK(djvu->open(NULL, file(L"book.djvu"), NULL, NULL, &d) == RIDA_ERR_FORMAT);

    fuzz(&a, argc > 1 ? atoi(argv[1]) : 400);

    for (int i = 0; i < PARTS; i++) {
        wchar_t name[32];
        _snwprintf(name, K_COUNT(name), L"%hs", part_names[i]);
        DeleteFileW(file(name));
        k_buf_free(&part[i]);
    }
    DeleteFileW(file(L"book.djvu")), DeleteFileW(file(L"index.djvu"));
    RemoveDirectoryW(folder);
    k_buf_free(&a), k_buf_free(&b), k_free(sheet1.ink), k_free(sheet2.ink);
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
