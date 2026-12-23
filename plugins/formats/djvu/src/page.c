/* Decodes the layers of a page: background, stencil, and the ink's colours. */
#include "codecs/codecs.h"
#include "djvu.h"
#include "kit/draw.h"

#define MAX_INCLUDES 8 /* nesting, against files that include themselves */

static int cancelled(const volatile long *c) { return c && *c; }

/* ---- shared dictionaries ------------------------------------------------- */

/* The dictionary of a component, with the ones it builds upon. Nested ones are
 * decoded privately: waiting for them in the cache could deadlock two threads
 * walking a cycle from different ends. */
static Jb2 *component_dict(RidaDoc *d, int comp, int depth, const volatile long *cancel) {
    size_t n;
    if (depth > MAX_INCLUDES) return NULL;
    u8 *data = doc_load(d, comp, &n);
    Chunks it;
    Chunk c;
    char type[5];
    Jb2 *parent = NULL, *dict = NULL;
    if (data && iff_open(&it, data, n, type)) {
        while (!dict && iff_next(&it, &c)) {
            if (!strcmp(c.id, "INCL") && !parent) {
                int inc = doc_find(d, (const char *)c.d, c.n);
                if (inc >= 0 && inc != comp) parent = component_dict(d, inc, depth + 1, cancel);
            } else if (!strcmp(c.id, "Djbz")) {
                dict = jb2_decode(c.d, c.n, parent, cancel);
                dict->parent = parent;
            }
        }
    }
    if (!dict) dict = parent;
    k_free(data);
    if (cancelled(cancel)) jb2_free(dict), dict = NULL;
    return dict;
}

static void *dict_load(RidaDoc *d, int comp, const volatile long *cancel, size_t *cost) {
    Jb2 *o = component_dict(d, comp, 0, cancel);
    *cost = jb2_size(o);
    return o;
}
static void dict_unload(void *v) { jb2_free(v); }
static const CacheOps dict_ops = {dict_load, dict_unload};

/* ---- layers -------------------------------------------------------------- */

static int mask_alloc(Page *p) {
    if (p->mask) return 1;
    p->stride = ((size_t)p->w + 63) / 64 * 8;
    p->mask = k_try_alloc(p->stride * (size_t)p->h);
    return p->mask != NULL;
}

/* Which palette entry each stamped shape has, painted in stamping order. */
static void color_blits(Page *p, const Jb2 *o, const u8 *index, size_t nindex) {
    if (!(p->ink = k_try_alloc((size_t)p->w * (size_t)p->h * sizeof(u16)))) return;
    for (int i = 0; i < o->nblits && (size_t)i * 2 + 1 < nindex; i++) {
        const Jb2Blit *b = &o->blits[i];
        const Jb2Shape *s = &o->shapes[b->shape];
        int color = k_be16(index + i * 2), top = p->h - b->bottom - s->h;
        if (color >= p->ncolors) color = 0;
        for (int y = K_MAX(0, -top); y < s->h && top + y < p->h; y++) {
            const u8 *row = s->bits + (size_t)y * (size_t)((s->w + 7) >> 3);
            u16 *to = p->ink + (size_t)(top + y) * (size_t)p->w;
            for (int x = K_MAX(0, -b->x); x < s->w && b->x + x < p->w; x++)
                if (row[x >> 3] >> (7 - (x & 7)) & 1) to[b->x + x] = (u16)color;
        }
    }
}

static void draw_jb2(Page *p, const Jb2 *o, const Chunk *palette) {
    i64 budget = (i64)1 << 30; /* bytes stamped: a damaged file could ask for days */
    if (!o->nblits || !mask_alloc(p)) return;
    for (int i = 0; i < o->nblits; i++) {
        const Jb2Blit *b = &o->blits[i];
        const Jb2Shape *s = &o->shapes[b->shape];
        budget -= (i64)s->h * ((s->w + 7) >> 3) + 16;
        if (budget < 0) return;
        jb2_stamp(p->mask, p->stride, p->w, p->h, s, b->x, p->h - b->bottom - s->h);
    }
    if (!palette || palette->n < 3) return;
    const u8 *q = palette->d, *end = q + palette->n;
    int indexed = q[0] >> 7, count = k_be16(q + 1);
    q += 3;
    count = (int)K_MIN((size_t)count, (size_t)(end - q) / 3);
    if (!count) return;
    p->palette = k_alloc((size_t)count * 4);
    p->ncolors = count;
    for (int i = 0; i < count; i++, q += 3) p->palette[i] = 0xFF000000 | (u32)q[2] << 16 | (u32)q[1] << 8 | q[0];
    if (!indexed || count == 1 || end - q < 3) return;
    KBuf index = {0};
    size_t want = (size_t)k_be24(q) * 2;
    bzz_decode(q + 3, (size_t)(end - q) - 3, &index, (size_t)1 << 26);
    color_blits(p, o, index.data, K_MIN(index.len, want));
    k_buf_free(&index);
}

/* The stencil as a fax. "MMR\0", whose last byte holds flags, the size, and
 * perhaps strips; the picture may be smaller than the page. */
static void draw_mmr(Page *p, const Chunk *c) {
    if (c->n < 8 || memcmp(c->d, "MMR", 3) || (c->d[3] & ~3)) return;
    int invert = c->d[3] & 1, striped = c->d[3] >> 1, w = k_be16(c->d + 4), h = k_be16(c->d + 6), per = h;
    const u8 *q = c->d + 8, *end = c->d + c->n;
    if (striped) {
        if (end - q < 2) return;
        per = k_be16(q), q += 2;
    }
    if (w < 1 || h < 1 || per < 1 || !mask_alloc(p)) return;
    for (int y0 = 0; y0 < h && q < end; y0 += per) {
        size_t n = (size_t)(end - q);
        if (striped) {
            if (n < 4) return;
            n = K_MIN((size_t)k_be32(q), n - 4);
            q += 4;
        }
        int rows = K_MIN(per, h - y0), got = 0;
        u8 *bits = codec_ccitt_decode(q, n, -1, w, rows, !invert, 0, 0, &got);
        q += n;
        if (!bits) continue;
        Jb2Shape s = {w, got, 0, 0, 0, 0, bits};
        jb2_stamp(p->mask, p->stride, p->w, p->h, &s, 0, p->h - h + y0);
        k_free(bits);
    }
}

/* How many page pixels a layer's pixel spans: sizes are rounded up. */
static int reduction(int page_w, int page_h, int w, int h) {
    for (int r = 1; r <= 12; r++)
        if ((page_w + r - 1) / r == w && (page_h + r - 1) / r == h) return r;
    /* Sloppy encoders: nearest ratio that covers the page. */
    int r = (page_w + w / 2) / w;
    return K_CLAMP(r, 1, 64);
}

static void set_layer(const Page *p, Pix *dst, Pix *src) {
    if (!src->px) return;
    if (dst->px) {
        k_free(src->px);
        return;
    }
    *dst = *src;
    dst->red = reduction(p->w, p->h, src->w, src->h);
}

static void layer_from_iw(const Page *p, Pix *dst, Iw *iw) {
    Pix t = {0, 0, 1, NULL};
    if (iw && iw_image(iw, &t)) set_layer(p, dst, &t);
}

static void layer_from_image(const Page *p, Pix *dst, const Chunk *c, int jpeg) {
    Pix t = {0, 0, 1, NULL};
    if (jpeg) {
        KImage *im = k_image_decode(c->d, c->n);
        if (!im) return;
        t.w = im->w, t.h = im->h, t.px = im->px;
        im->px = NULL;
        k_image_free(im);
    } else {
        int comps, alpha, space;
        u8 *s = codec_jpx_decode(c->d, c->n, &t.w, &t.h, &comps, &alpha, &space);
        if (!s) return;
        size_t n = (size_t)t.w * (size_t)t.h;
        if ((t.px = k_try_alloc(n * 4)))
            for (size_t i = 0; i < n; i++) {
                const u8 *q = s + i * (size_t)comps;
                u32 r = q[0], g = comps >= 3 ? q[1] : r, b = comps >= 3 ? q[2] : r;
                t.px[i] = 0xFF000000 | r << 16 | g << 8 | b;
            }
        k_free(s);
    }
    set_layer(p, dst, &t);
}

static void page_unload(void *v) {
    Page *p = v;
    if (!p) return;
    k_free(p->mask), k_free(p->bg.px), k_free(p->fg.px), k_free(p->ink), k_free(p->palette);
    k_free(p);
}

static void *page_load(RidaDoc *d, int index, const volatile long *cancel, size_t *cost) {
    if (!doc_meta(d, index)) return NULL;
    size_t n;
    u8 *data = doc_load(d, d->pages[index], &n);
    Chunks start, it;
    Chunk c, palette = {"", NULL, 0};
    char type[5];
    if (!data || !iff_open(&start, data, n, type)) {
        k_free(data);
        return NULL;
    }
    Page *p = k_alloc(sizeof(*p));
    p->w = d->meta[index].w, p->h = d->meta[index].h;
    Jb2 *shared = NULL, *own = NULL;
    Iw *bg = iw_new(), *fg = iw_new();
    int bg_ok = 1, fg_ok = 1;
    for (it = start; iff_next(&it, &c);)
        if (!strcmp(c.id, "FGbz")) palette = c; /* needed while the stencil is drawn */
    for (it = start; iff_next(&it, &c) && !cancelled(cancel);) {
        if (!strcmp(c.id, "INCL") && !shared) {
            int inc = doc_find(d, (const char *)c.d, c.n);
            if (inc >= 0 && d->comp[inc].kind == 'I') shared = cache_get(d->cache, d, &dict_ops, inc, cancel);
        } else if (!strcmp(c.id, "Djbz") && !own) {
            own = jb2_decode(c.d, c.n, shared, cancel);
        } else if (!strcmp(c.id, "Sjbz")) {
            Jb2 *o = jb2_decode(c.d, c.n, own ? own : shared, cancel);
            draw_jb2(p, o, palette.d ? &palette : NULL);
            jb2_free(o);
        } else if (!strcmp(c.id, "Smmr")) draw_mmr(p, &c);
        else if (!strcmp(c.id, "BG44") || !strcmp(c.id, "PM44") || !strcmp(c.id, "BM44"))
            bg_ok = bg_ok && iw_chunk(bg, c.d, c.n, cancel);
        else if (!strcmp(c.id, "FG44")) fg_ok = fg_ok && iw_chunk(fg, c.d, c.n, cancel);
        else if (!strcmp(c.id, "BGjp")) layer_from_image(p, &p->bg, &c, 1);
        else if (!strcmp(c.id, "FGjp")) layer_from_image(p, &p->fg, &c, 1);
        else if (!strcmp(c.id, "BG2k")) layer_from_image(p, &p->bg, &c, 0);
        else if (!strcmp(c.id, "FG2k")) layer_from_image(p, &p->fg, &c, 0);
    }
    if (!cancelled(cancel)) {
        layer_from_iw(p, &p->bg, bg);
        layer_from_iw(p, &p->fg, fg);
    }
    iw_free(bg), iw_free(fg);
    jb2_free(own);
    cache_release(d->cache, shared);
    k_free(data);
    if (cancelled(cancel)) {
        page_unload(p);
        return NULL;
    }
    size_t area = (size_t)p->w * (size_t)p->h;
    *cost = sizeof(*p) + (p->mask ? p->stride * (size_t)p->h : 0) + (p->ink ? area * 2 : 0) +
            (p->bg.px ? (size_t)p->bg.w * (size_t)p->bg.h * 4 : 0) + (p->fg.px ? (size_t)p->fg.w * (size_t)p->fg.h * 4 : 0);
    return p;
}

const CacheOps page_ops = {page_load, page_unload};
