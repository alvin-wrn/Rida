/* JPEG 2000: the JP2 boxes, the headers of the codestream, and the final
 * picture. */
#include "jpx.h"
#include "codecs.h"

#define MAX_TILES 65535
#define MAX_PIXELS ((i64)1 << 28)

enum { SOC = 0xFF4F, SIZ = 0xFF51, COD, COC, QCD = 0xFF5C, QCC, RGN, POC, PPM, PPT, SOT = 0xFF90, SOD = 0xFF93, EOC = 0xFFD9 };

/* ---- codestream headers -------------------------------------------------- */

static int read_size(Jpx *j, const u8 *d, size_t n) {
    if (n < 36) return 0;
    i64 v[8];
    for (int i = 0; i < 8; i++) {
        v[i] = k_be32(d + 2 + i * 4);
        if (v[i] > INT32_MAX) return 0;
    }
    int ncomp = k_be16(d + 34);
    if (ncomp < 1 || ncomp > JPX_MAX_COMPS || n < 36 + (size_t)ncomp * 3) return 0;
    if (v[0] <= v[2] || v[1] <= v[3] || !v[4] || !v[5] || v[6] > v[2] || v[7] > v[3] || v[6] + v[4] <= v[2] ||
        v[7] + v[5] <= v[3] || (v[0] - v[2]) * (v[1] - v[3]) > MAX_PIXELS)
        return 0;
    j->x1 = (int)v[0], j->y1 = (int)v[1], j->x0 = (int)v[2], j->y0 = (int)v[3];
    j->tw = (int)v[4], j->th = (int)v[5], j->tx0 = (int)v[6], j->ty0 = (int)v[7];
    i64 across = (v[0] - v[6] + v[4] - 1) / v[4], down = (v[1] - v[7] + v[5] - 1) / v[5];
    if (across > MAX_TILES || down > MAX_TILES || across * down > MAX_TILES) return 0;
    j->across = (int)across, j->down = (int)down;
    for (int i = 0; i < ncomp; i++) {
        JpxComp *c = &j->comp[i];
        const u8 *q = d + 36 + i * 3;
        c->depth = (q[0] & 127) + 1, c->is_signed = q[0] >> 7, c->dx = q[1], c->dy = q[2];
        if (c->depth > 38 || !c->dx || !c->dy) return 0;
        c->x0 = (int)((v[2] + c->dx - 1) / c->dx), c->y0 = (int)((v[3] + c->dy - 1) / c->dy);
        c->w = (int)((v[0] + c->dx - 1) / c->dx) - c->x0, c->h = (int)((v[1] + c->dy - 1) / c->dy) - c->y0;
    }
    j->ncomp = ncomp;
    return 1;
}

/* The part COD and COC have in common. */
static int read_coding(JpxCoding *c, const u8 *d, size_t n, int precincts) {
    if (n < 5 || d[0] > JPX_MAX_LEVELS || d[1] > 8 || d[2] > 8 || d[1] + d[2] > 8) return 0;
    if (precincts && n < 5 + (size_t)d[0] + 1) return 0;
    c->levels = d[0];
    c->xcb = d[1] + 2, c->ycb = d[2] + 2;
    c->style = d[3];
    c->reversible = d[4] == 1;
    memset(c->precinct, 0xFF, sizeof(c->precinct));
    if (precincts) memcpy(c->precinct, d + 5, (size_t)c->levels + 1);
    return 1;
}

static int read_quant(JpxCoding *c, const u8 *d, size_t n) {
    if (n < 2) return 0;
    size_t size = d[0] & 31 ? 2 : 1;
    c->quant_style = d[0] & 31, c->guard = d[0] >> 5;
    c->nsteps = (int)K_MIN((n - 1) / size, (size_t)K_COUNT(c->step));
    for (int i = 0; i < c->nsteps; i++) c->step[i] = size == 1 ? d[1 + i] : k_be16(d + 1 + i * 2);
    return c->nsteps > 0;
}

/* A marker segment that may appear in the main header and in a tile's. */
static int read_parameters(const Jpx *j, JpxParams *p, int marker, const u8 *d, size_t n, int *own_poc) {
    int c = 0;
    if (marker == COC || marker == QCC || marker == RGN) {
        /* Component numbers take one byte: more than 256 are not accepted. */
        if (n < 2 || (c = d[0]) >= j->ncomp) return 0;
        d++, n--;
    }
    switch (marker) {
    case COD: {
        JpxCoding t = {0};
        if (n < 10 || d[1] > 4 || !read_coding(&t, d + 5, n - 5, d[0] & 1)) return 0;
        p->order = d[1], p->layers = k_be16(d + 2), p->mct = d[4];
        for (int i = 0; i < j->ncomp; i++)
            if (!p->c[i].own_coding) read_coding(&p->c[i], d + 5, n - 5, d[0] & 1);
        return 1;
    }
    case COC:
        if (!read_coding(&p->c[c], d + 1, n - 1, d[0] & 1)) return 0;
        p->c[c].own_coding = 1;
        return 1;
    case QCD: {
        JpxCoding t = {0};
        if (!read_quant(&t, d, n)) return 0;
        for (int i = 0; i < j->ncomp; i++)
            if (!p->c[i].own_quant) read_quant(&p->c[i], d, n);
        return 1;
    }
    case QCC:
        if (!read_quant(&p->c[c], d, n)) return 0;
        p->c[c].own_quant = 1;
        return 1;
    case RGN:
        if (n < 2 || d[0] != 0) return 0;
        p->c[c].roi_shift = K_MIN(d[1], 37);
        return 1;
    case POC: /* a tile's replaces the main one; more of the same tile add up */
        if (!*own_poc) p->npoc = 0, *own_poc = 1;
        for (; n >= 7 && p->npoc < K_COUNT(p->poc); d += 7, n -= 7) {
            JpxProgression g = {d[0], d[4], d[1], d[5] ? d[5] : 256, k_be16(d + 2), d[6]};
            if (g.order > 4) return 0;
            p->poc[p->npoc++] = g;
        }
        return 1;
    }
    return 1; /* everything else is optional */
}

/* Packet headers stored apart come in numbered pieces. PPM ones, once joined,
 * have a length before what belongs to each tile-part. */
typedef struct PackedHeaders {
    const u8 *d[256];
    size_t n[256];
} PackedHeaders;

static void join(const PackedHeaders *h, KBuf *out) {
    for (int i = 0; i < 256; i++)
        if (h->d[i]) k_buf_append(out, h->d[i], h->n[i]);
}

/* Reads the tile-part whose SOT marker is at `sot`; returns where the next
 * marker should be, or NULL to stop. */
static const u8 *read_tile_part(Jpx *j, const u8 *sot, const u8 *end, const KBuf *ppm, size_t *ppm_at) {
    if (end - sot < 12) return NULL;
    int index = k_be16(sot + 4);
    u32 size = k_be32(sot + 6);
    const u8 *stop = !size || size > (size_t)(end - sot) ? end : sot + size, *p = sot + 12;
    if (index >= j->across * j->down || (size && size < 14)) return NULL;
    JpxTile *t = &j->tile[index];
    t->seen = 1;
    PackedHeaders ppt = {{0}, {0}};
    int apart = 0;
    for (;;) {
        if (stop - p < 2) return stop;
        int marker = k_be16(p);
        if (marker == SOD) break;
        if (stop - p < 4 || p[0] != 0xFF) return stop;
        size_t len = k_be16(p + 2);
        if (len < 2 || len > (size_t)(stop - p) - 2) return stop;
        if (marker == PPT) {
            if (len > 3) ppt.d[p[4]] = p + 5, ppt.n[p[4]] = len - 3, apart = 1;
        } else if (marker >= COD && marker <= POC) {
            if (!t->par) { /* its own copy; a tile's COD beats even the main COC */
                t->par = k_alloc(sizeof(*t->par));
                *t->par = j->par;
                for (int i = 0; i < j->ncomp; i++) t->par->c[i].own_coding = t->par->c[i].own_quant = 0;
            }
            read_parameters(j, t->par, marker, p + 4, len - 2, &t->own_poc);
        }
        p += 2 + len;
    }
    p += 2;
    if (apart) {
        t->separate = 1;
        join(&ppt, &t->headers);
    } else if (ppm->len - *ppm_at >= 4) {
        size_t n = k_be32(ppm->data + *ppm_at);
        *ppm_at += 4;
        n = K_MIN(n, ppm->len - *ppm_at);
        t->separate = 1;
        k_buf_append(&t->headers, ppm->data + *ppm_at, n);
        *ppm_at += n;
    }
    k_buf_append(&t->data, p, (size_t)(stop - p));
    return stop;
}

static int read_codestream(Jpx *j, const u8 *d, size_t n) {
    const u8 *p = d + 2, *end = d + n;
    PackedHeaders *packed = k_alloc(sizeof(*packed));
    int coding = 0, quant = 0, own_poc = 0;
    KBuf ppm = {0};
    size_t ppm_at = 0;
    while (end - p >= 4) {
        int marker = k_be16(p);
        if (marker == SOT || marker == EOC) break;
        size_t len = k_be16(p + 2);
        if (p[0] != 0xFF || len < 2 || len > (size_t)(end - p) - 2) break;
        const u8 *q = p + 4;
        size_t m = len - 2;
        if (!j->ncomp) {
            if (marker == SIZ && !read_size(j, q, m)) break;
        } else if (marker == PPM) {
            if (m > 1) packed->d[q[0]] = q + 1, packed->n[q[0]] = m - 1;
        } else {
            int ok = read_parameters(j, &j->par, marker, q, m, &own_poc);
            coding |= ok && marker == COD;
            quant |= ok && marker == QCD;
        }
        p += 2 + len;
    }
    if (coding && quant) {
        join(packed, &ppm);
        j->tile = k_alloc((size_t)(j->across * j->down) * sizeof(*j->tile));
        while (p && end - p >= 2 && k_be16(p) == SOT) p = read_tile_part(j, p, end, &ppm, &ppm_at);
    }
    k_buf_free(&ppm);
    k_free(packed);
    return j->tile != NULL;
}

/* ---- JP2 boxes ----------------------------------------------------------- */

enum { SPACE_UNKNOWN, SPACE_GRAY, SPACE_RGB, SPACE_CMYK, SPACE_SYCC = 100 };

typedef struct Span { const u8 *d; size_t n; } Span;
typedef struct Boxes {
    Span code, palette, map, channels;
    int space; /* as codec_jpx_decode reports it, or SPACE_SYCC */
} Boxes;

static int next_box(const u8 **p, const u8 *end, u32 *type, Span *s) {
    size_t left = (size_t)(end - *p), head = 8;
    if (left < 8) return 0;
    u64 len = k_be32(*p);
    *type = k_be32(*p + 4);
    if (len == 1) {
        if (left < 16) return 0;
        len = (u64)k_be32(*p + 8) << 32 | k_be32(*p + 12);
        head = 16;
    } else if (!len) len = left;
    if (len < head) return 0;
    len = K_MIN(len, left);
    s->d = *p + head, s->n = (size_t)len - head;
    *p += len;
    return 1;
}

static int color_space(Span s) {
    if (s.d[0] == 1 && s.n >= 7) {
        u32 v = k_be32(s.d + 3);
        return v == 16 ? SPACE_RGB : v == 17 ? SPACE_GRAY : v == 18 ? SPACE_SYCC : v == 12 ? SPACE_CMYK : SPACE_UNKNOWN;
    }
    if (s.d[0] != 2 || s.n < 23) return SPACE_UNKNOWN;
    const u8 *icc = s.d + 3 + 16; /* the profile's own colour space */
    return !memcmp(icc, "GRAY", 4) ? SPACE_GRAY : !memcmp(icc, "RGB ", 4) ? SPACE_RGB
         : !memcmp(icc, "CMYK", 4) ? SPACE_CMYK : SPACE_UNKNOWN;
}

#define BOX(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))

static void read_boxes(Boxes *b, const u8 *p, const u8 *end, int depth) {
    u32 type;
    Span s;
    while (next_box(&p, end, &type, &s)) {
        if (type == BOX('j', 'p', '2', 'h') && !depth) read_boxes(b, s.d, s.d + s.n, 1);
        else if (type == BOX('j', 'p', '2', 'c') && !b->code.d) b->code = s;
        else if (type == BOX('c', 'o', 'l', 'r') && s.n >= 3 && !b->space) b->space = color_space(s); /* the first understood */
        else if (type == BOX('p', 'c', 'l', 'r')) b->palette = s;
        else if (type == BOX('c', 'm', 'a', 'p')) b->map = s;
        else if (type == BOX('c', 'd', 'e', 'f')) b->channels = s;
    }
}

/* ---- the picture --------------------------------------------------------- */

typedef struct Channel { /* a component, perhaps through a palette column */
    const JpxComp *c;
    int mapped, size;
    u8 table[1024];
} Channel;

static u8 to_8(u32 v, int depth) {
    if (depth == 8) return (u8)v;
    if (depth > 8) return (u8)(v * 255.0f / (float)((1u << depth) - 1) + 0.5f);
    return (u8)(v * 255 / ((1u << depth) - 1));
}

static void palette_column(Channel *c, const u8 *p, int entries, int columns, int column) {
    size_t row = 0, offset = 0;
    for (int i = 0; i < columns; i++) {
        if (i == column) offset = row;
        row += (size_t)((p[3 + i] & 127) + 8) / 8;
    }
    int depth = (p[3 + column] & 127) + 1, bytes = (depth + 7) / 8;
    c->mapped = 1, c->size = K_MIN(entries, K_COUNT(c->table));
    for (int e = 0; e < c->size; e++) {
        const u8 *q = p + 3 + columns + row * (size_t)e + offset;
        c->table[e] = bytes == 1 ? to_8(q[0], depth) : to_8(k_be16(q), bytes == 2 ? depth : 16);
    }
}

static int make_channels(const Jpx *j, const Boxes *b, Channel *ch) {
    int n = 0, usable = 0;
    if (b->palette.n > 3 && b->map.n >= 4) {
        const u8 *p = b->palette.d;
        size_t need = 3 + (size_t)p[2], row = 0;
        for (int i = 0; i < p[2] && need <= b->palette.n; i++) row += (size_t)((p[3 + i] & 127) + 8) / 8;
        usable = k_be16(p) > 0 && row > 0 && need + row * k_be16(p) <= b->palette.n;
        for (size_t i = 0; usable && i + 4 <= b->map.n && n < JPX_MAX_COMPS; i += 4) {
            const u8 *m = b->map.d + i;
            if (k_be16(m) >= j->ncomp) continue;
            ch[n].c = &j->comp[k_be16(m)], ch[n].mapped = 0;
            if (m[2] == 1 && m[3] < p[2]) palette_column(&ch[n], p, k_be16(p), p[2], m[3]);
            n++;
        }
    }
    if (n) return n;
    for (; n < j->ncomp; n++) ch[n].c = &j->comp[n], ch[n].mapped = 0;
    return n;
}

/* Decides which channels go out and in what order: the colours by their
 * association, then one opacity channel if there is any. */
static int order_channels(const Boxes *b, int n, int *order, int *has_alpha) {
    int place[JPX_MAX_COMPS], count = 0, alpha = -1;
    for (int i = 0; i < n; i++) place[i] = i + 1, order[i] = i;
    if (b->channels.n < 8) return n;
    const u8 *p = b->channels.d;
    for (size_t i = 0; i < k_be16(p) && 2 + (i + 1) * 6 <= b->channels.n; i++) {
        const u8 *q = p + 2 + i * 6;
        int c = k_be16(q), type = k_be16(q + 2);
        if (c >= n) continue;
        place[c] = type == 0 ? k_be16(q + 4) : 0;
        if ((type == 1 || type == 2) && alpha < 0) alpha = c;
    }
    for (int k = 1; k <= n; k++)
        for (int i = 0; i < n && count < n; i++)
            if (place[i] == k) order[count++] = i;
    if (!count) return n;
    if (alpha >= 0 && count < n) order[count++] = alpha, *has_alpha = 1;
    return count;
}

static void fill_channel(const Jpx *j, const Channel *ch, u8 *out, int w, int h, int step) {
    const JpxComp *c = ch->c;
    int depth = K_MIN(c->depth, 16);
    if (c->w < 1 || c->h < 1) return;
    for (int y = 0; y < h; y++) {
        int cy = K_CLAMP((y + j->y0) / c->dy - c->y0, 0, c->h - 1);
        const u16 *row = c->plane + (size_t)cy * (size_t)c->w;
        u8 *o = out + (size_t)y * (size_t)w * (size_t)step;
        for (int x = 0; x < w; x++, o += step) {
            u32 v = row[c->dx == 1 ? K_MIN(x, c->w - 1) : K_CLAMP((x + j->x0) / c->dx - c->x0, 0, c->w - 1)];
            *o = ch->mapped ? ch->table[K_MIN(v, (u32)ch->size - 1)] : to_8(v, depth);
        }
    }
}

static void ycc_to_rgb(u8 *p, size_t n, int step) {
    for (size_t i = 0; i < n; i++, p += step) {
        float y = p[0], u = (float)p[1] - 128, v = (float)p[2] - 128;
        float c[3] = {y + 1.402f * v, y - 0.344136f * u - 0.714136f * v, y + 1.772f * u};
        for (int k = 0; k < 3; k++) p[k] = (u8)(K_CLAMP(c[k], 0, 255) + 0.5f);
    }
}

static u8 *picture(Jpx *j, Boxes *b, int *w, int *h, int *comps, int *has_alpha, int *colorspace) {
    for (int i = 0; i < j->ncomp; i++) {
        JpxComp *c = &j->comp[i];
        if (!(c->plane = k_try_alloc((size_t)c->w * (size_t)c->h * sizeof(u16)))) return NULL;
    }
    int order[JPX_MAX_COMPS], width = j->x1 - j->x0, height = j->y1 - j->y0;
    size_t area = (size_t)width * (size_t)height;
    Channel *ch = k_alloc(JPX_MAX_COMPS * sizeof(*ch));
    int n = order_channels(b, make_channels(j, b, ch), order, has_alpha), colors = n - *has_alpha;
    u8 *out = k_try_alloc(area * (size_t)n);
    if (out) {
        for (int i = 0; i < j->across * j->down; i++) jpx_tile_decode(j, i);
        for (int i = 0; i < n; i++) fill_channel(j, &ch[order[i]], out + i, width, height, n);
        if (b->space == SPACE_SYCC && colors >= 3) ycc_to_rgb(out, area, n), b->space = SPACE_RGB;
        if (!b->space) b->space = colors == 1 ? SPACE_GRAY : colors == 3 ? SPACE_RGB : SPACE_UNKNOWN;
        int needs = b->space == SPACE_GRAY ? 1 : b->space == SPACE_RGB ? 3 : 4;
        *colorspace = colors >= needs && b->space <= SPACE_CMYK ? b->space : SPACE_UNKNOWN;
        *w = width, *h = height, *comps = n;
    }
    k_free(ch);
    return out;
}

u8 *codec_jpx_decode(const u8 *d, size_t n, int *w, int *h, int *comps, int *has_alpha, int *colorspace) {
    *w = *h = *comps = *has_alpha = *colorspace = 0;
    Boxes b = {{0}, {0}, {0}, {0}, 0};
    if (n >= 2 && k_be16(d) == SOC) b.code.d = d, b.code.n = n;
    else read_boxes(&b, d, d + n, 0);
    for (size_t i = 0; !b.code.d && i + 4 <= n; i++) /* no usable boxes: look for SOC followed by SIZ */
        if (k_be32(d + i) == 0xFF4FFF51) b.code.d = d + i, b.code.n = n - i;
    if (b.code.n < 4 || k_be16(b.code.d) != SOC) return NULL;

    Jpx *j = k_alloc(sizeof(*j));
    u8 *out = read_codestream(j, b.code.d, b.code.n) ? picture(j, &b, w, h, comps, has_alpha, colorspace) : NULL;
    if (!out) *has_alpha = 0;
    for (int i = 0; i < j->ncomp; i++) k_free(j->comp[i].plane);
    for (int i = 0; j->tile && i < j->across * j->down; i++)
        k_free(j->tile[i].par), k_buf_free(&j->tile[i].data), k_buf_free(&j->tile[i].headers);
    k_free(j->tile);
    k_free(j);
    return out;
}
