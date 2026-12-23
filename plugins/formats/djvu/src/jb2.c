/*
 * JB2: bilevel pictures coded as a library of shapes and the places where each
 * is stamped. Coordinates of the format grow upwards from the bottom left; the
 * shapes are stored here top row first.
 */
#include "djvu.h"
#include "zp.h"

#define BIG_POSITIVE 262142
#define BIG_NEGATIVE (-262143)
#define PIXEL_BUDGET ((i64)1 << 29) /* of all the shapes of one stream */

/* Integers are coded along a binary tree of decisions that grows on demand. */
typedef struct NumCtx { int root; } NumCtx;
typedef struct Cell {
    int child[2];
    ZpCtx ctx;
} Cell;

enum {
    REC_START, REC_NEW, REC_NEW_LIBRARY, REC_NEW_IMAGE, REC_REFINE, REC_REFINE_LIBRARY, REC_REFINE_IMAGE, REC_COPY,
    REC_NON_MARK, REC_INHERIT_OR_RESET, REC_COMMENT, REC_END
};

typedef struct Dec {
    Zp z;
    Jb2 *out;
    const volatile long *cancel;
    i64 budget;
    int bad;
    Cell *cells;
    int ncells, ccells;
    struct {
        NumCtx comment_byte, comment_len, record, match, abs_x, abs_y, size_x, size_y, image_size, inherited;
        NumCtx rel_x_cur, rel_x_last, rel_y_cur, rel_y_last, rel_w, rel_h;
    } num;
    ZpCtx refine_flag, offset_type, direct[1024], cross[2048];
    int width, height;
    int last_left, last_right, last_bottom, row_left, row_bottom;
    int recent[3], recent_at; /* bottoms of the last three shapes of the line */
} Dec;

static int number(Dec *s, int low, int high, NumCtx *ctx) {
    int *slot = &ctx->root, phase = 1, negative = 0, cutoff = 0, node = -1, side = 0;
    u32 range = 0xFFFFFFFF;
    if (zp_eof(&s->z)) s->bad = 1;
    if (s->bad) return low;
    while (range != 1) {
        if (!*slot) {
            if (!s->ncells) s->ncells = 1; /* 0 means "none" */
            int id = s->ncells++;
            K_GROW(s->cells, s->ncells, s->ccells);
            memset(&s->cells[id], 0, sizeof(Cell));
            if (node < 0) ctx->root = id;
            else s->cells[node].child[side] = id; /* K_GROW may have moved *slot */
            node = id;
        } else node = *slot;
        int yes = low >= cutoff || (high >= cutoff && zp_decode(&s->z, &s->cells[node].ctx));
        side = yes;
        slot = &s->cells[node].child[side];
        if (phase == 1) { /* the sign */
            negative = !yes;
            if (negative) {
                int t = -low - 1;
                low = -high - 1, high = t;
            }
            phase = 2, cutoff = 1;
        } else if (phase == 2) { /* the magnitude: 1, 3, 7, 15... */
            if (yes) cutoff += cutoff + 1;
            else {
                phase = 3;
                range = (u32)(cutoff + 1) / 2;
                if (range == 1) cutoff = 0;
                else cutoff -= (int)(range / 2);
            }
        } else { /* bisection */
            range /= 2;
            if (range != 1) cutoff += yes ? (int)(range / 2) : -(int)(range / 2);
            else if (!yes) cutoff--;
        }
    }
    return negative ? -cutoff - 1 : cutoff;
}

static void reset_numbers(Dec *s) {
    s->ncells = 0;
    memset(&s->num, 0, sizeof(s->num));
}

/* ---- shapes -------------------------------------------------------------- */

static int shape_bit(const Jb2Shape *p, int x, int y) {
    if (x < 0 || y < 0 || x >= p->w || y >= p->h) return 0;
    return p->bits[(size_t)y * (size_t)((p->w + 7) >> 3) + (size_t)(x >> 3)] >> (7 - (x & 7)) & 1;
}

/* Tight box, inclusive and in the coordinates of the format: positions are
 * coded relative to it. An empty shape gets right = top = -1. */
static void measure(Jb2Shape *p) {
    size_t stride = (size_t)((p->w + 7) >> 3);
    int first = -1, last = -1, left = p->w, right = -1;
    for (int y = 0; y < p->h; y++) {
        const u8 *row = p->bits + (size_t)y * stride;
        int a = 0, b = (int)stride - 1;
        while (a <= b && !row[a]) a++;
        if (a > b) continue;
        while (!row[b]) b--;
        if (first < 0) first = y;
        last = y;
        int l = a * 8, r = b * 8 + 7;
        while (!shape_bit(p, l, y)) l++;
        while (!shape_bit(p, r, y)) r--;
        left = K_MIN(left, l), right = K_MAX(right, r);
    }
    p->left = right < 0 ? 0 : left;
    p->right = right;
    p->top = first < 0 ? -1 : p->h - 1 - first;
    p->bottom = first < 0 ? 0 : p->h - 1 - last;
}

static void pack_row(u8 *dst, const u8 *row, int w) {
    for (int x = 0; x < w; x++) dst[x >> 3] |= (u8)(row[x] << (7 - (x & 7)));
}

static void direct_row(Dec *s, u8 *row, const u8 *up1, const u8 *up2, int w) {
    u32 c = (u32)(up2[0] << 8 | up2[1] << 7 | up1[0] << 4 | up1[1] << 3 | up1[2] << 2);
    for (int x = 0; x < w; x++) {
        int bit = zp_decode(&s->z, &s->direct[c]);
        row[x] = (u8)bit;
        c = (c << 1 & 0x37A) | (u32)(up2[x + 2] << 7 | up1[x + 3] << 2 | bit);
    }
}

/* xup, xmid, xdn: the reference shape's rows above, level with and below. */
static void cross_row(Dec *s, u8 *row, const u8 *up1, const u8 *xup, const u8 *xmid, const u8 *xdn, int w) {
    u32 c = (u32)(up1[0] << 9 | up1[1] << 8 | xup[0] << 6 | xmid[-1] << 5 | xmid[0] << 4 | xmid[1] << 3 | xdn[-1] << 2 |
                  xdn[0] << 1 | xdn[1]);
    for (int x = 0; x < w; x++) {
        int bit = zp_decode(&s->z, &s->cross[c]);
        row[x] = (u8)bit;
        c = (c << 1 & 0x636) | (u32)(up1[x + 2] << 8 | bit << 7 | xup[x + 1] << 6 | xmid[x + 2] << 3 | xdn[x + 2]);
    }
}

static void reference_row(u8 *dst, const Jb2Shape *ref, int dx, int y, int w) {
    memset(dst - 2, 0, (size_t)w + 6);
    if (y < 0 || y >= ref->h) return;
    int a = K_MAX(-2, -dx), b = K_MIN(w + 3, ref->w - dx);
    for (int x = a; x < b; x++) dst[x] = (u8)shape_bit(ref, x + dx, y);
}

/* Reads a w x h shape, refining `ref` unless it is NULL. Returns its index. */
static int read_shape(Dec *s, int w, int h, const Jb2Shape *ref) {
    if (s->bad || w < 0 || h < 0 || (s->budget -= (i64)w * (h + 8) + 64) < 0) {
        s->bad = 1;
        return -1;
    }
    Jb2Shape p = {w, h, 0, -1, 0, -1, NULL};
    size_t stride = (size_t)((w + 7) >> 3), pad = (size_t)w + 8;
    u8 *out = k_arena_alloc(&s->out->arena, stride * (size_t)h + 1);
    p.bits = out;
    u8 *work = k_alloc(pad * 6);
    u8 *rows[3] = {work + 2, work + pad + 2, work + pad * 2 + 2};
    u8 *refs[3] = {work + pad * 3 + 2, work + pad * 4 + 2, work + pad * 5 + 2};
    int dx = 0, dy = 0;
    if (ref) { /* the centres of both boxes coincide */
        int rw = ref->right - ref->left + 1, rh = ref->top - ref->bottom + 1;
        dx = (w / 2 - w + 1) - (rw / 2 - ref->right);
        dy = (h / 2 - h + 1) - (rh / 2 - ref->top);
        /* From here on, in rows counted from the top. */
        dy = ref->h - 1 - (h - 1 + dy);
        reference_row(refs[0], ref, dx, dy - 1, w);
        reference_row(refs[1], ref, dx, dy, w);
    }
    for (int y = 0; y < h; y++) {
        if (zp_eof(&s->z) || (s->cancel && *s->cancel)) {
            s->bad = 1;
            break;
        }
        u8 *row = rows[y % 3];
        const u8 *up1 = rows[(y + 2) % 3], *up2 = rows[(y + 1) % 3];
        if (ref) {
            reference_row(refs[(y + 2) % 3], ref, dx, dy + y + 1, w);
            cross_row(s, row, up1, refs[y % 3], refs[(y + 1) % 3], refs[(y + 2) % 3], w);
        } else direct_row(s, row, up1, up2, w);
        pack_row(out + (size_t)y * stride, row, w);
    }
    k_free(work);
    measure(&p);
    K_PUSH(s->out->shapes, s->out->nshapes, s->out->cshapes, p);
    return s->out->nshapes - 1;
}

/* ---- positions ----------------------------------------------------------- */

static void start_line(Dec *s, int bottom) {
    s->recent[0] = s->recent[1] = s->recent[2] = bottom;
    s->recent_at = 0;
}

/* The median makes the baseline immune to one descender or superscript. */
static int next_baseline(Dec *s, int bottom) {
    s->recent_at = (s->recent_at + 1) % 3;
    s->recent[s->recent_at] = bottom;
    int a = s->recent[0], b = s->recent[1], c = s->recent[2];
    return a >= b ? (a > c ? K_MAX(b, c) : a) : (a < c ? K_MIN(b, c) : a);
}

static void stamp(Dec *s, int shape, int x, int bottom) {
    if (s->bad || shape < 0) return;
    Jb2Blit b = {shape, x, bottom};
    K_PUSH(s->out->blits, s->out->nblits, s->out->cblits, b);
}

static void place(Dec *s, int shape, int w, int h, int dx, int dy) {
    int left, bottom;
    if (zp_decode(&s->z, &s->offset_type)) {
        left = s->row_left + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_x_last);
        int top = s->row_bottom + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_y_last);
        bottom = top - h + 1;
        s->row_left = left;
        s->row_bottom = s->last_bottom = bottom;
        start_line(s, bottom);
    } else {
        left = s->last_right + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_x_cur);
        bottom = s->last_bottom + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_y_cur);
        s->last_bottom = next_baseline(s, bottom);
    }
    s->last_left = left;
    s->last_right = left + w - 1;
    /* Damaged streams could walk away for ever and overflow. */
    if (left < -(1 << 28) || left > 1 << 28 || bottom < -(1 << 28) || bottom > 1 << 28) s->bad = 1;
    else stamp(s, shape, left - 1 - dx, bottom - 1 - dy);
}

/* ---- records ------------------------------------------------------------- */

static void add_to_library(Jb2 *o, int shape) {
    if (shape >= 0) K_PUSH(o->library, o->nlibrary, o->clibrary, shape);
}

static void inherit(Dec *s, const Jb2 *dict) {
    int n = number(s, 0, BIG_POSITIVE, &s->num.inherited);
    if (!dict) {
        s->bad |= n > 0;
        return;
    }
    Jb2 *o = s->out;
    n = K_MIN(n, dict->nlibrary);
    for (int i = 0; i < n; i++) { /* the pixels stay with the dictionary */
        K_PUSH(o->shapes, o->nshapes, o->cshapes, dict->shapes[dict->library[i]]);
        add_to_library(o, o->nshapes - 1);
    }
}

static int matched(Dec *s) {
    if (!s->out->nlibrary) {
        s->bad = 1;
        return -1;
    }
    int i = number(s, 0, s->out->nlibrary - 1, &s->num.match);
    if (i < 0 || i >= s->out->nlibrary) {
        s->bad = 1;
        return -1;
    }
    return s->out->library[i];
}

/* Returns 0 after the last record. */
static int record(Dec *s, const Jb2 *dict, int *started) {
    Jb2 *o = s->out;
    int type = number(s, REC_START, REC_END, &s->num.record);
    if (s->bad || type == REC_END) return 0;
    if (!*started && type != REC_START && type != REC_INHERIT_OR_RESET && type != REC_COMMENT) return 0;
    switch (type) {
    case REC_START:
        s->width = o->w = number(s, 0, BIG_POSITIVE, &s->num.image_size);
        s->height = o->h = number(s, 0, BIG_POSITIVE, &s->num.image_size);
        zp_decode(&s->z, &s->refine_flag); /* "a lossless version may follow": nothing to do */
        s->last_left = 1 + s->width;
        s->row_left = s->last_right = 0;
        s->row_bottom = s->last_bottom = s->height;
        start_line(s, s->height);
        *started = 1;
        break;
    case REC_NEW: case REC_NEW_LIBRARY: case REC_NEW_IMAGE: case REC_NON_MARK: {
        int w = number(s, 0, BIG_POSITIVE, &s->num.size_x), h = number(s, 0, BIG_POSITIVE, &s->num.size_y);
        int p = read_shape(s, w, h, NULL);
        if (type == REC_NON_MARK) {
            int x = number(s, 1, s->width, &s->num.abs_x), top = number(s, 1, s->height, &s->num.abs_y);
            stamp(s, p, x - 1, top - h);
        } else if (type != REC_NEW_LIBRARY) place(s, p, w, h, 0, 0);
        if (type == REC_NEW || type == REC_NEW_LIBRARY) add_to_library(o, p);
        break;
    }
    case REC_REFINE: case REC_REFINE_LIBRARY: case REC_REFINE_IMAGE: {
        int m = matched(s);
        if (m < 0) break;
        Jb2Shape ref = o->shapes[m];
        int w = ref.right - ref.left + 1 + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_w);
        int h = ref.top - ref.bottom + 1 + number(s, BIG_NEGATIVE, BIG_POSITIVE, &s->num.rel_h);
        int p = read_shape(s, w, h, &ref);
        if (type != REC_REFINE_LIBRARY) place(s, p, w, h, 0, 0);
        if (type != REC_REFINE_IMAGE) add_to_library(o, p);
        break;
    }
    case REC_COPY: {
        int m = matched(s);
        if (m < 0) break;
        const Jb2Shape *p = &o->shapes[m];
        place(s, m, p->right - p->left + 1, p->top - p->bottom + 1, p->left, p->bottom);
        break;
    }
    case REC_INHERIT_OR_RESET:
        if (*started) reset_numbers(s);
        else inherit(s, dict);
        break;
    case REC_COMMENT:
        for (int n = number(s, 0, BIG_POSITIVE, &s->num.comment_len); n > 0 && !s->bad; n--)
            number(s, 0, 255, &s->num.comment_byte);
        break;
    }
    return !s->bad;
}

Jb2 *jb2_decode(const u8 *d, size_t n, const Jb2 *dict, const volatile long *cancel) {
    Dec *s = k_alloc(sizeof(*s));
    Jb2 *o = k_alloc(sizeof(*o));
    int started = 0;
    s->out = o;
    s->cancel = cancel;
    s->budget = PIXEL_BUDGET;
    zp_init(&s->z, d, n);
    while (record(s, dict, &started)) {}
    o->damaged = s->bad || !started;
    k_free(s->cells);
    k_free(s);
    return o;
}

void jb2_free(Jb2 *o) {
    if (!o) return;
    jb2_free(o->parent);
    k_arena_free(&o->arena);
    k_free(o->shapes), k_free(o->library), k_free(o->blits);
    k_free(o);
}

size_t jb2_size(const Jb2 *o) { return o ? o->arena.total + (size_t)o->cshapes * sizeof(Jb2Shape) + jb2_size(o->parent) : 0; }

/* Ors a shape into a packed bitmap whose rows go from the top down. */
void jb2_stamp(u8 *dst, size_t stride, int w, int h, const Jb2Shape *p, int x, int y) {
    int y0 = K_MAX(0, -y), y1 = K_MIN(p->h, h - y), src_stride = (p->w + 7) >> 3, shift = x & 7;
    if (x >= w || x + p->w <= 0) return;
    int byte = (x - shift) / 8; /* exact, also for negative x */
    int i0 = K_MAX(0, -byte - 1), i1 = K_MIN(src_stride, (w + 7) / 8 - byte);
    for (int j = y0; j < y1; j++) {
        const u8 *s = p->bits + (size_t)j * (size_t)src_stride;
        u8 *t = dst + (size_t)(y + j) * stride + byte;
        for (int i = i0; i < i1; i++) {
            if (!s[i]) continue;
            if (byte + i >= 0) t[i] |= (u8)(s[i] >> shift);
            if (shift && (size_t)(byte + i + 1) < stride) t[i + 1] |= (u8)(s[i] << (8 - shift));
        }
    }
}
