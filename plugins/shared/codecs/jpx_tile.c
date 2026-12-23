/*
 * A tile: its division into components, resolutions, bands, precincts and
 * code-blocks (T.800 annex B), the packets that fill them, and the way back
 * from coefficients to samples.
 */
#include "jpx.h"

#define MAX_PARTS (1 << 21) /* precincts and code-blocks of a tile, against absurd headers */
#define MAX_POINTS (1 << 24)       /* positions visited by a progression */

static i64 ceil_div(i64 a, i64 b) { return (a + b - 1) / b; } /* a >= 0 */
static i64 ceil_shift(i64 a, int s) { return (a + ((i64)1 << s) - 1) >> s; }

/* ---- structure ----------------------------------------------------------- */

typedef struct Node { /* of a tag tree */
    int value, low;
    struct Node *parent;
} Node;

typedef struct Piece { /* bytes a packet brought for a block */
    const u8 *d;
    size_t len;
    struct Piece *next;
} Piece;

typedef struct Block {
    int x, y, w, h; /* in the coefficient buffer */
    int included, zero_planes, length_bits, passes;
    JpxSegment *seg;
    int nseg, cseg;
    Piece *first, **last;
    int new_from; /* what the packet being read adds */
    u32 *new_len;
} Block;

typedef struct Cell { /* what a precinct has of one band */
    int across, down;
    Block *block;
    Node *inclusion, *zeros; /* leaves */
} Cell;

typedef struct Precinct {
    Cell cell[3];
    int next_layer, ready;
} Precinct;

typedef struct Band {
    int kind;
    i64 x0, y0, x1, y1;
    int at_x, at_y; /* quadrant in the coefficient buffer */
    int planes;
    float step;
} Band;

typedef struct Resolution {
    i64 x0, y0, x1, y1;
    int ppx, ppy; /* log2 of the precinct size */
    int across, down, nbands;
    Band band[3];
    Precinct *prec;
} Resolution;

typedef struct TileComp {
    i64 x0, y0, x1, y1;
    int w, h;
    Resolution *res;
    int any;    /* some block has data */
    void *coef; /* i32 or float */
} TileComp;

typedef struct Tile {
    Jpx *j;
    const JpxParams *par;
    KArena arena;
    i64 x0, y0, x1, y1;
    int parts;
    TileComp c[JPX_MAX_COMPS];
    /* Packets. */
    const u8 *p, *end;   /* bodies, and headers unless they are apart */
    const u8 *hp, *hend; /* where headers are read */
    int separate, stop;
    u32 byte;
    int left, bad;
} Tile;

static Node *tag_tree(KArena *a, int w, int h) {
    size_t total = 1;
    for (int x = w, y = h; x > 1 || y > 1; x = (x + 1) / 2, y = (y + 1) / 2) total += (size_t)x * (size_t)y;
    Node *leaves = k_arena_alloc(a, total * sizeof(Node)), *level = leaves;
    for (size_t i = 0; i < total; i++) leaves[i].value = INT32_MAX;
    while (w > 1 || h > 1) {
        Node *up = level + (size_t)w * (size_t)h;
        int half = (w + 1) / 2;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) level[y * w + x].parent = &up[(y / 2) * half + x / 2];
        level = up;
        w = half, h = (h + 1) / 2;
    }
    return leaves;
}

static void band_quantisation(const JpxCoding *k, Band *b, int depth, int res) {
    int i = res ? 3 * (res - 1) + b->kind : 0, gain = b->kind == BAND_LL ? 0 : b->kind == BAND_HH ? 2 : 1;
    int raw = i < k->nsteps ? k->step[i] : 0, exponent, mantissa = 0;
    if (k->quant_style == 0) exponent = raw >> 3;
    else if (k->quant_style == 1) { /* derived from the lowest band */
        exponent = (k->step[0] >> 11) - (res ? res - 1 : 0);
        mantissa = k->step[0] & 0x7FF;
    } else exponent = raw >> 11, mantissa = raw & 0x7FF;
    b->planes = k->guard + exponent - 1 + k->roi_shift;
    int e = K_CLAMP(depth + gain - exponent, -60, 60);
    double step = 1 + mantissa / 2048.0;
    b->step = (float)(e < 0 ? step / (double)((i64)1 << -e) : step * (double)((i64)1 << e));
}

static int build_component(Tile *t, int index) {
    const JpxComp *c = &t->j->comp[index];
    const JpxCoding *k = &t->par->c[index];
    TileComp *q = &t->c[index];
    q->x0 = ceil_div(t->x0, c->dx), q->x1 = ceil_div(t->x1, c->dx);
    q->y0 = ceil_div(t->y0, c->dy), q->y1 = ceil_div(t->y1, c->dy);
    q->w = (int)(q->x1 - q->x0), q->h = (int)(q->y1 - q->y0);
    q->res = k_arena_alloc(&t->arena, (size_t)(k->levels + 1) * sizeof(*q->res));
    for (int r = 0; r <= k->levels; r++) {
        Resolution *s = &q->res[r];
        int down = k->levels - r;
        s->x0 = ceil_shift(q->x0, down), s->x1 = ceil_shift(q->x1, down);
        s->y0 = ceil_shift(q->y0, down), s->y1 = ceil_shift(q->y1, down);
        s->ppx = k->precinct[r] & 15, s->ppy = k->precinct[r] >> 4;
        if (r && (!s->ppx || !s->ppy)) return 0;
        i64 across = s->x1 > s->x0 ? ceil_shift(s->x1, s->ppx) - (s->x0 >> s->ppx) : 0;
        i64 high = s->y1 > s->y0 ? ceil_shift(s->y1, s->ppy) - (s->y0 >> s->ppy) : 0;
        if (across * high > MAX_PARTS - t->parts) return 0;
        s->across = (int)across, s->down = (int)high;
        t->parts += s->across * s->down;
        s->prec = k_arena_alloc(&t->arena, (size_t)(across * high) * sizeof(*s->prec) + 1);
        s->nbands = r ? 3 : 1;
        for (int i = 0; i < s->nbands; i++) {
            Band *b = &s->band[i];
            b->kind = r ? BAND_HL + i : BAND_LL;
            int nb = r ? down + 1 : down, hx = b->kind == BAND_HL || b->kind == BAND_HH, hy = b->kind >= BAND_LH;
            i64 ox = hx ? (i64)1 << (nb - 1) : 0, oy = hy ? (i64)1 << (nb - 1) : 0;
            b->x0 = ceil_shift(q->x0 - ox, nb), b->x1 = ceil_shift(q->x1 - ox, nb);
            b->y0 = ceil_shift(q->y0 - oy, nb), b->y1 = ceil_shift(q->y1 - oy, nb);
            if (hx) b->at_x = (int)(q->res[r - 1].x1 - q->res[r - 1].x0);
            if (hy) b->at_y = (int)(q->res[r - 1].y1 - q->res[r - 1].y0);
            band_quantisation(k, b, c->depth, r);
        }
    }
    return 1;
}

/* The blocks of a precinct are laid out when its first packet comes. */
static int build_precinct(Tile *t, const JpxCoding *k, const Resolution *s, int res, int index, Precinct *p) {
    i64 px = (s->x0 >> s->ppx) + index % s->across, py = (s->y0 >> s->ppy) + index / s->across;
    int ppx = s->ppx - (res > 0), ppy = s->ppy - (res > 0);
    int xcb = K_MIN(k->xcb, ppx), ycb = K_MIN(k->ycb, ppy);
    p->ready = 1;
    for (int i = 0; i < s->nbands; i++) {
        const Band *b = &s->band[i];
        Cell *c = &p->cell[i];
        i64 x0 = K_MAX(b->x0, px << ppx), x1 = K_MIN(b->x1, (px + 1) << ppx);
        i64 y0 = K_MAX(b->y0, py << ppy), y1 = K_MIN(b->y1, (py + 1) << ppy);
        if (x0 >= x1 || y0 >= y1) continue;
        i64 bx = x0 >> xcb, by = y0 >> ycb;
        i64 across = ceil_shift(x1, xcb) - bx, down = ceil_shift(y1, ycb) - by;
        if (across * down > MAX_PARTS - t->parts) return 0;
        t->parts += (int)(across * down);
        c->across = (int)across, c->down = (int)down;
        c->block = k_arena_alloc(&t->arena, (size_t)(across * down) * sizeof(Block));
        c->inclusion = tag_tree(&t->arena, c->across, c->down);
        c->zeros = tag_tree(&t->arena, c->across, c->down);
        for (int n = 0; n < c->across * c->down; n++) {
            Block *q = &c->block[n];
            i64 u = bx + n % c->across, v = by + n / c->across;
            i64 u0 = K_MAX(x0, u << xcb), u1 = K_MIN(x1, (u + 1) << xcb);
            i64 v0 = K_MAX(y0, v << ycb), v1 = K_MIN(y1, (v + 1) << ycb);
            q->x = b->at_x + (int)(u0 - b->x0), q->y = b->at_y + (int)(v0 - b->y0);
            q->w = (int)(u1 - u0), q->h = (int)(v1 - v0);
            q->length_bits = 3;
            q->last = &q->first;
        }
    }
    return 1;
}

/* ---- packet headers ------------------------------------------------------ */

static int bit(Tile *t) {
    if (!t->left) {
        t->left = t->byte == 0xFF ? 7 : 8; /* a zero is stuffed after FF */
        if (t->hp < t->hend) t->byte = *t->hp++;
        else t->byte = 0, t->bad = 1;
    }
    return t->byte >> --t->left & 1;
}

static u32 bits(Tile *t, int n) {
    u32 v = 0;
    while (n--) v = v << 1 | (u32)bit(t);
    return v;
}

/* Is the leaf below `limit`? Reads only what the tree does not know yet. */
static int tag_below(Tile *t, Node *leaf, int limit) {
    Node *path[32];
    int n = 0, low = 0;
    for (Node *q = leaf; q && n < 32; q = q->parent) path[n++] = q;
    while (n--) {
        Node *q = path[n];
        if (q->low < low) q->low = low;
        while (q->low < limit && q->low < q->value && !t->bad) {
            if (bit(t)) q->value = q->low;
            else q->low++;
        }
        low = q->low;
    }
    return leaf->value < limit;
}

static int read_pass_count(Tile *t) {
    if (!bit(t)) return 1;
    if (!bit(t)) return 2;
    u32 v = bits(t, 2);
    if (v < 3) return 3 + (int)v;
    v = bits(t, 5);
    if (v < 31) return 6 + (int)v;
    return 37 + (int)bits(t, 7);
}

/* How many passes the coder run starting at pass `at` may have. */
static int run_limit(int style, int at) {
    if (style & STYLE_TERMINATE) return 1;
    if (!(style & STYLE_BYPASS)) return 1000;
    if (at < 10) return 10 - at;
    int k = (at - 10) % 3; /* two raw passes, one cleanup */
    return k == 2 ? 1 : 2 - k;
}

static void add_segment(Tile *t, Block *b, int style) {
    if (b->nseg == b->cseg) { /* grown in the arena: there are few */
        int cap = b->cseg ? b->cseg * 2 : 1;
        JpxSegment *s = k_arena_alloc(&t->arena, (size_t)cap * sizeof(*s));
        if (b->nseg) memcpy(s, b->seg, (size_t)b->nseg * sizeof(*s));
        b->seg = s, b->cseg = cap;
    }
    JpxSegment s = {0, run_limit(style, b->passes), 0};
    b->seg[b->nseg++] = s;
}

static void block_header(Tile *t, const JpxCoding *k, Block *b, Node *inclusion, Node *zeros, int layer) {
    if (b->included ? !bit(t) : !tag_below(t, inclusion, layer + 1)) return;
    if (t->bad) return;
    if (!b->included) {
        int z = 1;
        while (!tag_below(t, zeros, z) && z < 80 && !t->bad) z++;
        b->zero_planes = z - 1;
        b->included = 1;
    }
    int passes = read_pass_count(t);
    while (bit(t) && !t->bad) b->length_bits++;
    int open = b->nseg && b->seg[b->nseg - 1].passes < b->seg[b->nseg - 1].max_passes;
    b->new_from = b->nseg - open;
    u32 lens[170];
    int n = 0;
    for (int i = b->new_from; passes > 0; i++) {
        if (i == b->nseg) add_segment(t, b, k->style);
        JpxSegment *s = &b->seg[i];
        int take = K_MIN(passes, s->max_passes - s->passes), extra = 0;
        while (take >> (extra + 1)) extra++;
        if (b->length_bits + extra > 32) t->bad = 1;
        if (t->bad) return;
        lens[n++] = bits(t, b->length_bits + extra);
        s->passes += take;
        b->passes += take;
        passes -= take;
    }
    b->new_len = k_arena_alloc(&t->arena, (size_t)n * sizeof(u32));
    memcpy(b->new_len, lens, (size_t)n * sizeof(u32));
}

static void block_body(Tile *t, TileComp *c, Block *b) {
    if (!b->new_len) return;
    for (int i = b->new_from; i < b->nseg; i++) {
        size_t len = b->new_len[i - b->new_from], left = (size_t)(t->end - t->p);
        if (len > left) len = left, t->stop = 1; /* cut: use what there is, then give up */
        Piece *p = k_arena_alloc(&t->arena, sizeof(*p));
        p->d = t->p, p->len = len;
        *b->last = p;
        b->last = &p->next;
        b->seg[i].len += len;
        t->p += len;
        c->any = 1;
    }
    b->new_len = NULL;
}

static void packet(Tile *t, int comp, int res, int index, int layer) {
    TileComp *c = &t->c[comp];
    const JpxCoding *k = &t->par->c[comp];
    Resolution *s = &c->res[res];
    Precinct *p = &s->prec[index];
    if (t->stop || p->next_layer != layer) return; /* a progression change may name packets again */
    if ((t->p >= t->end && !t->separate) || (!p->ready && !build_precinct(t, k, s, res, index, p))) {
        t->stop = 1;
        return;
    }
    p->next_layer++;
    if (t->end - t->p >= 6 && t->p[0] == 0xFF && t->p[1] == 0x91) t->p += 6; /* SOP */
    if (!t->separate) t->hp = t->p, t->hend = t->end;
    t->byte = 0, t->left = 0, t->bad = 0;
    if (bit(t))
        for (int i = 0; i < s->nbands; i++) {
            Cell *q = &p->cell[i];
            for (int n = 0; n < q->across * q->down && !t->bad; n++)
                block_header(t, k, &q->block[n], &q->inclusion[n], &q->zeros[n], layer);
        }
    if (t->byte == 0xFF && t->hp < t->hend) t->hp++; /* the stuffed byte belongs to the header */
    if (t->hend - t->hp >= 2 && t->hp[0] == 0xFF && t->hp[1] == 0x92) t->hp += 2; /* EPH */
    if (!t->separate) t->p = t->hp;
    if (t->bad) {
        t->stop = 1;
        return;
    }
    for (int i = 0; i < s->nbands; i++)
        for (int n = 0; n < p->cell[i].across * p->cell[i].down; n++) block_body(t, c, &p->cell[i].block[n]);
}

/* ---- progression --------------------------------------------------------- */

static i64 gcd(i64 a, i64 b) {
    while (b) {
        i64 r = a % b;
        a = b, b = r;
    }
    return a;
}

/* The precinct of a resolution that starts at reference point (x, y), or -1. */
static int precinct_at(const Tile *t, int comp, int res, i64 x, i64 y) {
    const JpxComp *c = &t->j->comp[comp];
    const Resolution *s = &t->c[comp].res[res];
    int down = t->par->c[comp].levels - res;
    i64 mx = ((i64)1 << s->ppx) - 1, my = ((i64)1 << s->ppy) - 1;
    if (!s->across || !s->down) return -1;
    if (y % ((i64)c->dy << (s->ppy + down)) && !(y == t->y0 && (s->y0 & my))) return -1;
    if (x % ((i64)c->dx << (s->ppx + down)) && !(x == t->x0 && (s->x0 & mx))) return -1;
    i64 px = (ceil_div(x, (i64)c->dx << down) >> s->ppx) - (s->x0 >> s->ppx);
    i64 py = (ceil_div(y, (i64)c->dy << down) >> s->ppy) - (s->y0 >> s->ppy);
    if (px < 0 || py < 0 || px >= s->across || py >= s->down) return -1;
    return (int)(py * s->across + px);
}

/* The three orders that go by position. Those with the resolution or the
 * component outside of the position loops call this once for each. */
static void by_position(Tile *t, const JpxProgression *g, int c0, int c1, int r0, int r1) {
    i64 step_x = 0, step_y = 0;
    for (int c = c0; c < c1; c++)
        for (int r = r0; r < K_MIN(r1, t->par->c[c].levels + 1); r++) {
            int down = t->par->c[c].levels - r;
            step_x = gcd((i64)t->j->comp[c].dx << (t->c[c].res[r].ppx + down), step_x);
            step_y = gcd((i64)t->j->comp[c].dy << (t->c[c].res[r].ppy + down), step_y);
        }
    if (!step_x || !step_y) return;
    i64 points = ((t->x1 - t->x0) / step_x + 2) * ((t->y1 - t->y0) / step_y + 2);
    if (points > MAX_POINTS) return; /* no sane file has so many places for so few precincts */
    for (i64 y = t->y0; y < t->y1; y = (y / step_y + 1) * step_y)
        for (i64 x = t->x0; x < t->x1; x = (x / step_x + 1) * step_x)
            for (int c = c0; c < c1; c++)
                for (int r = r0; r < K_MIN(r1, t->par->c[c].levels + 1); r++) {
                    if (t->stop) return;
                    int k = precinct_at(t, c, r, x, y);
                    for (int l = 0; k >= 0 && l < g->layers && !t->stop; l++) packet(t, c, r, k, l);
                }
}

static void progression(Tile *t, const JpxProgression *g) {
    int most = 0;
    for (int c = g->comp0; c < g->comp1; c++) most = K_MAX(most, t->par->c[c].levels + 1);
    int r1 = K_MIN(g->res1, most);
    if (g->order <= 1) { /* layer and resolution, or the reverse; then component and position */
        int outer = g->order ? r1 : g->layers, inner = g->order ? g->layers : r1;
        for (int a = g->order ? g->res0 : 0; a < outer; a++)
            for (int b = g->order ? 0 : g->res0; b < inner; b++)
                for (int c = g->comp0; c < g->comp1; c++) {
                    int l = g->order ? b : a, r = g->order ? a : b;
                    if (r > t->par->c[c].levels) continue;
                    int n = t->c[c].res[r].across * t->c[c].res[r].down;
                    for (int k = 0; k < n && !t->stop; k++) packet(t, c, r, k, l);
                    if (t->stop) return;
                }
    } else if (g->order == 2) { /* resolution, position, component */
        for (int r = g->res0; r < r1; r++) by_position(t, g, g->comp0, g->comp1, r, r + 1);
    } else if (g->order == 3) { /* position, component, resolution */
        by_position(t, g, g->comp0, g->comp1, g->res0, r1);
    } else { /* component, position, resolution */
        for (int c = g->comp0; c < g->comp1; c++) by_position(t, g, c, c + 1, g->res0, r1);
    }
}

/* ---- samples ------------------------------------------------------------- */

static void decode_block(TileComp *c, const JpxCoding *k, const Band *band, const Block *b, JpxBlockCoder *coder, KBuf *tmp) {
    if (!b->nseg) return;
    tmp->len = 0;
    /* A run is finished before the next one begins, so joining the pieces in
     * order of arrival gives the runs one after the other. */
    for (const Piece *p = b->first; p; p = p->next) k_buf_append(tmp, p->d, p->len);
    const i32 *v = jpx_block_decode(coder, tmp->data, tmp->len, b->seg, b->nseg, b->w, b->h, band->planes - b->zero_planes,
                                    band->kind, k->style);
    if (!v) return;
    float half = band->step * 0.5f;
    int roi = k->roi_shift < 31 ? k->roi_shift : 0;
    for (int y = 0; y < b->h; y++) {
        size_t at = (size_t)(b->y + y) * (size_t)c->w + (size_t)b->x;
        for (int x = 0; x < b->w; x++, at++) {
            i32 m = *v++;
            if (!m) continue;
            i32 a = m < 0 ? -m : m;
            if (roi && (u32)a >> 1 >= 1u << roi) a >>= roi; /* the region of interest was coded that much higher */
            if (k->reversible) ((i32 *)c->coef)[at] = m < 0 ? -(a >> 1) : a >> 1;
            else ((float *)c->coef)[at] = (m < 0 ? -half : half) * (float)a;
        }
    }
}

static void decode_component(Tile *t, int index, JpxBlockCoder *coder, KBuf *tmp) {
    TileComp *c = &t->c[index];
    const JpxCoding *k = &t->par->c[index];
    if (c->w < 1 || c->h < 1 || !(c->coef = k_try_alloc((size_t)c->w * (size_t)c->h * 4)) || !c->any) return;
    for (int r = 0; r <= k->levels; r++) {
        Resolution *s = &c->res[r];
        for (int p = 0; p < s->across * s->down; p++)
            for (int i = 0; i < s->nbands; i++) {
                const Cell *q = &s->prec[p].cell[i];
                for (int n = 0; n < q->across * q->down; n++) decode_block(c, k, &s->band[i], &q->block[n], coder, tmp);
            }
        int w = (int)(s->x1 - s->x0), h = (int)(s->y1 - s->y0), ox = (int)(s->x0 & 1), oy = (int)(s->y0 & 1);
        if (!r) continue;
        if (k->reversible) jpx_wavelet_53(c->coef, (size_t)c->w, ox, oy, w, h);
        else jpx_wavelet_97(c->coef, (size_t)c->w, ox, oy, w, h);
    }
}

static void undo_color_transform(Tile *t) {
    TileComp *c = t->c;
    int reversible = t->par->c[0].reversible;
    for (int i = 0; i < 3; i++)
        if (!c[i].coef || c[i].w != c[0].w || c[i].h != c[0].h || t->par->c[i].reversible != reversible) return;
    size_t n = (size_t)c[0].w * (size_t)c[0].h;
    if (reversible) {
        i32 *a = c[0].coef, *b = c[1].coef, *d = c[2].coef;
        for (size_t i = 0; i < n; i++) {
            u32 u = (u32)b[i], v = (u32)d[i], g = (u32)a[i] - (u32)((i32)(u + v) >> 2);
            a[i] = (i32)(v + g), b[i] = (i32)g, d[i] = (i32)(u + g);
        }
    } else {
        float *a = c[0].coef, *b = c[1].coef, *d = c[2].coef;
        for (size_t i = 0; i < n; i++) {
            float y = a[i], u = b[i], v = d[i];
            a[i] = y + 1.402f * v;
            b[i] = y - 0.344136f * u - 0.714136f * v;
            d[i] = y + 1.772f * u;
        }
    }
}

/* Signed samples are moved to the unsigned range too: the caller gets 8-bit
 * values and has no use for the sign. */
static void store(Tile *t, int index) {
    const JpxComp *o = &t->j->comp[index];
    const TileComp *c = &t->c[index];
    if (!c->coef) return;
    int extra = K_MAX(o->depth - 16, 0), top = (1 << (o->depth - extra)) - 1, exact = t->par->c[index].reversible;
    i64 middle = (i64)1 << (o->depth - 1);
    float add = (float)middle + 0.5f, unit = 1.0f / (float)((i64)1 << extra), most = (float)top;
    int x0 = (int)(c->x0 - o->x0), y0 = (int)(c->y0 - o->y0); /* never outside: both come from the same grid */
    for (int y = 0; y < c->h && y0 + y < o->h; y++) {
        u16 *row = o->plane + (size_t)(y0 + y) * (size_t)o->w + x0;
        int n = K_MIN(c->w, o->w - x0);
        if (exact) {
            const i32 *s = (const i32 *)c->coef + (size_t)y * (size_t)c->w;
            for (int x = 0; x < n; x++) {
                i64 v = (s[x] + middle) >> extra;
                row[x] = (u16)K_CLAMP(v, 0, top);
            }
        } else {
            const float *s = (const float *)c->coef + (size_t)y * (size_t)c->w;
            for (int x = 0; x < n; x++) {
                float v = (s[x] + add) * unit;
                row[x] = (u16)(v > 0 ? K_MIN(v, most) : 0); /* 0 for a NaN too */
            }
        }
    }
}

void jpx_tile_decode(Jpx *j, int index) {
    JpxTile *in = &j->tile[index];
    if (!in->seen) return;
    Tile *t = k_alloc(sizeof(*t));
    t->j = j, t->par = in->par ? in->par : &j->par;
    i64 x = j->tx0 + (i64)(index % j->across) * j->tw, y = j->ty0 + (i64)(index / j->across) * j->th;
    t->x0 = K_MAX(x, j->x0), t->x1 = K_MIN(x + j->tw, j->x1);
    t->y0 = K_MAX(y, j->y0), t->y1 = K_MIN(y + j->th, j->y1);
    t->p = in->data.data, t->end = t->p + in->data.len;
    t->separate = in->separate;
    t->hp = in->headers.data, t->hend = t->hp + in->headers.len;
    int ok = t->x0 < t->x1 && t->y0 < t->y1;
    for (int c = 0; c < j->ncomp && ok; c++) ok = build_component(t, c);
    if (ok) {
        JpxProgression whole = {0, JPX_MAX_LEVELS + 1, 0, j->ncomp, t->par->layers, t->par->order};
        if (!t->par->npoc) progression(t, &whole);
        for (int i = 0; i < t->par->npoc && !t->stop; i++) {
            JpxProgression g = t->par->poc[i];
            g.comp1 = K_MIN(g.comp1, j->ncomp);
            g.layers = K_MIN(g.layers, t->par->layers);
            progression(t, &g);
        }
        JpxBlockCoder *coder = jpx_block_new();
        KBuf tmp = {0};
        for (int c = 0; c < j->ncomp; c++) decode_component(t, c, coder, &tmp);
        k_buf_free(&tmp);
        jpx_block_free(coder);
        if (t->par->mct && j->ncomp >= 3) undo_color_transform(t);
        for (int c = 0; c < j->ncomp; c++) store(t, c);
        for (int c = 0; c < j->ncomp; c++) k_free(t->c[c].coef);
    }
    k_arena_free(&t->arena);
    k_free(t);
}
