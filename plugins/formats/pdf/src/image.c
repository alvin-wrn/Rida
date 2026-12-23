/* Decodes images to premultiplied ARGB: samples, colour, then masks. */
#include "image.h"

#include "codecs/codecs.h"

#include <math.h>

#define MAX_LEVEL 10
#define MAX_SIDE 60000

typedef struct Raster {
    u8 *data;
    size_t len, stride;
    int w, h, n, bpc;
} Raster;

/* ---- samples ------------------------------------------------------------ */

static const Obj *entry(Doc *d, const Obj *o, const char *key, const char *short_key) {
    return get2(d, &o->u.st->dict, key, short_key);
}

static int is_stencil(Doc *d, const Obj *o) {
    const Obj *im = entry(d, o, "ImageMask", "IM");
    return im->type == O_BOOL && im->u.i;
}

static int dims(Doc *d, const Obj *o, int *w, int *h) {
    if (o->type != O_STREAM) return 0;
    i64 a = obj_int(entry(d, o, "Width", "W"), 0), b = obj_int(entry(d, o, "Height", "H"), 0);
    if (a < 1 || b < 1 || a > MAX_SIDE || b > MAX_SIDE) return 0;
    *w = (int)a;
    *h = (int)b;
    return 1;
}

int image_size(Doc *d, const Obj *o, int *w, int *h) {
    if (!dims(d, o, w, h)) return 0;
    const Obj *masks[2] = {get(d, &o->u.st->dict, "SMask"), get(d, &o->u.st->dict, "Mask")};
    for (int i = 0; i < 2; i++) {
        int mw, mh;
        if (!dims(d, masks[i], &mw, &mh)) continue;
        *w = K_MAX(*w, mw);
        *h = K_MAX(*h, mh);
    }
    return 1;
}

/* JPEG files from Adobe store inverted CMYK, which PDF passes through as it is
 * (a Decode array undoes it) while the kit already straightens it. */
static int jpeg_is_adobe(const u8 *p, size_t n) {
    for (size_t i = 2; i + 4 < n && p[i] == 0xFF;) {
        int m = p[i + 1];
        if (m == 0xFF) {
            i++;
            continue;
        }
        if (m == 0xDA) break;
        if (m == 0xEE && i + 9 < n && !memcmp(p + i + 4, "Adobe", 5)) return 1;
        i += 2 + (size_t)k_be16(p + i + 2);
    }
    return 0;
}

/* Fills `r`; for JPEG 2000 also reports the colour space and opacity it found. */
static int decode_samples(Doc *d, const Obj *o, Raster *r, int comps, int bpc, int *jpx_alpha, int *found_comps) {
    KBuf b = {0};
    ImageFilter filter;
    const Obj *pa;
    *jpx_alpha = *found_comps = 0;
    stream_decode(d, o, &b, (size_t)1 << 30, &filter, &pa);
    r->n = comps;
    r->bpc = bpc;
    switch (filter) {
    case FILTER_NONE:
        r->data = b.data;
        r->len = b.len;
        r->stride = ((size_t)r->w * (size_t)comps * (size_t)bpc + 7) / 8;
        return r->data != NULL;
    case FILTER_DCT: {
        const u8 *p = b.data;
        size_t n = b.len;
        while (n > 2 && !(p[0] == 0xFF && p[1] == 0xD8)) p++, n--; /* stray leading bytes */
        r->data = k_jpeg_decode(p, n, (int)get_int(d, pa, "ColorTransform", -1), &r->w, &r->h, &r->n);
        if (r->data && r->n == 4 && jpeg_is_adobe(p, n))
            for (size_t i = 0, total = (size_t)r->w * (size_t)r->h * 4; i < total; i++) r->data[i] = (u8)~r->data[i];
        r->bpc = 8;
        break;
    }
    case FILTER_JPX: {
        int alpha = 0, space = 0;
        r->data = codec_jpx_decode(b.data, b.len, &r->w, &r->h, &r->n, &alpha, &space);
        r->bpc = 8;
        *jpx_alpha = alpha;
        break;
    }
    case FILTER_CCITT: {
        int columns = (int)K_CLAMP(get_int(d, pa, "Columns", 1728), 1, MAX_SIDE);
        int rows = (int)K_CLAMP(get_int(d, pa, "Rows", 0), 0, MAX_SIDE), got = 0;
        const Obj *black = get(d, pa, "BlackIs1"), *align = get(d, pa, "EncodedByteAlign"), *eol = get(d, pa, "EndOfLine");
        r->data = codec_ccitt_decode(b.data, b.len, (int)get_int(d, pa, "K", 0), columns, rows ? rows : r->h,
                                     black->type == O_BOOL && black->u.i, align->type == O_BOOL && align->u.i,
                                     eol->type == O_BOOL && eol->u.i, &got);
        r->bpc = r->n = *found_comps = 1;
        r->stride = ((size_t)columns + 7) / 8;
        r->len = r->stride * (size_t)K_MAX(got, 0);
        r->w = K_MIN(r->w, columns);
        k_buf_free(&b);
        return r->data != NULL;
    }
    case FILTER_JBIG2: {
        KBuf g = {0};
        const Obj *globals = get(d, pa, "JBIG2Globals");
        if (globals->type == O_STREAM) stream_decode(d, globals, &g, (size_t)1 << 28, NULL, NULL);
        r->data = codec_jbig2_decode(b.data, b.len, g.data, g.len, r->w, r->h);
        k_buf_free(&g);
        r->bpc = r->n = *found_comps = 1;
        r->stride = ((size_t)r->w + 7) / 8;
        r->len = r->stride * (size_t)r->h;
        for (size_t i = 0; r->data && i < r->len; i++) r->data[i] = (u8)~r->data[i]; /* PDF wants 0 = black */
        k_buf_free(&b);
        return r->data != NULL;
    }
    }
    k_buf_free(&b);
    r->stride = (size_t)r->w * (size_t)r->n;
    r->len = r->stride * (size_t)r->h;
    *found_comps = r->n;
    return r->data != NULL;
}

/* One row as bytes, one per sample. 16-bit samples keep their high byte. */
static void unpack(const Raster *r, const u8 *s, u8 *out) {
    int total = r->w * r->n;
    switch (r->bpc) {
    case 8: memcpy(out, s, (size_t)total); break;
    case 16:
        for (int i = 0; i < total; i++) out[i] = s[i * 2];
        break;
    case 1:
        for (int i = 0; i < total; i++) out[i] = s[i >> 3] >> (7 - (i & 7)) & 1;
        break;
    case 2:
        for (int i = 0; i < total; i++) out[i] = s[i >> 2] >> (6 - (i & 3) * 2) & 3;
        break;
    default:
        for (int i = 0; i < total; i++) out[i] = s[i >> 1] >> (4 - (i & 1) * 4) & 15;
        break;
    }
}

static int top_value(int bpc) { return bpc >= 8 ? 255 : (1 << bpc) - 1; }

/* ---- colour ------------------------------------------------------------- */

typedef struct Converter {
    const ColorSpace *cs;
    int n;
    int direct;               /* bytes are already R, G, B */
    u32 lut[256];             /* n == 1 */
    float (*decode)[256];     /* per component, raw sample to colour value */
    int key[8], has_key;      /* colour key mask */
    struct { u64 k; u32 c; } memo[1024];
} Converter;

static void converter_init(Converter *c, const ColorSpace *cs, const Raster *r, const float *decode, int decode_n) {
    int top = top_value(r->bpc);
    c->cs = cs;
    c->n = r->n;
    c->decode = k_alloc((size_t)r->n * sizeof(*c->decode));
    int natural = 1;
    for (int i = 0; i < r->n; i++) {
        float rg[2], def[2];
        cs_range(cs, i, r->bpc >= 8 ? 8 : r->bpc, def);
        rg[0] = decode_n >= r->n * 2 ? decode[i * 2] : def[0];
        rg[1] = decode_n >= r->n * 2 ? decode[i * 2 + 1] : def[1];
        natural &= rg[0] == 0 && rg[1] == 1;
        for (int v = 0; v <= top; v++) c->decode[i][v] = rg[0] + (float)v / (float)top * (rg[1] - rg[0]);
    }
    c->direct = natural && cs->kind == CS_RGB && top == 255;
    if (r->n == 1)
        for (int v = 0; v <= top; v++) c->lut[v] = cs_rgb(cs, &c->decode[0][v]);
    memset(c->memo, 0xFF, sizeof(c->memo));
}

static u32 convert_slow(Converter *c, const u8 *s) {
    u64 k = 0;
    int cacheable = c->n < 8;
    if (cacheable) {
        for (int i = 0; i < c->n; i++) k = k << 8 | s[i];
        size_t h = (size_t)((k * 0x9E3779B97F4A7C15ull) >> 54);
        if (c->memo[h].k == k) return c->memo[h].c;
        float v[MAX_COMPS];
        for (int i = 0; i < c->n; i++) v[i] = c->decode[i][s[i]];
        c->memo[h].k = k;
        return c->memo[h].c = cs_rgb(c->cs, v);
    }
    float v[MAX_COMPS];
    for (int i = 0; i < c->n; i++) v[i] = c->decode[i][s[i]];
    return cs_rgb(c->cs, v);
}

static void convert_row(Converter *c, const u8 *s, int w, u32 *out) {
    if (c->n == 1) {
        for (int x = 0; x < w; x++) out[x] = c->lut[s[x]];
    } else if (c->direct) {
        for (int x = 0; x < w; x++, s += 3) out[x] = 0xFF000000u | (u32)s[0] << 16 | (u32)s[1] << 8 | s[2];
        s -= (ptrdiff_t)w * 3;
    } else {
        for (int x = 0; x < w; x++) out[x] = convert_slow(c, s + (size_t)x * (size_t)c->n);
    }
    for (int x = 0; c->has_key && x < w; x++) {
        const u8 *q = s + (size_t)x * (size_t)c->n;
        int inside = 1;
        for (int i = 0; i < c->n && inside; i++) inside = q[i] >= c->key[i * 2] && q[i] <= c->key[i * 2 + 1];
        if (inside) out[x] = 0;
    }
}

static int shrunk(int v, int level) { return (v + (1 << level) - 1) >> level; }

static KImage *reduce_color(const Raster *r, Converter *c, int level) {
    int f = 1 << level, ow = shrunk(r->w, level), oh = shrunk(r->h, level);
    KImage *im = k_image_new(ow, oh);
    if (!im) return NULL;
    im->opaque = !c->has_key;
    u8 *samples = k_alloc((size_t)r->w * (size_t)r->n + 16);
    u32 *line = k_alloc((size_t)r->w * sizeof(u32)), *acc = level ? k_alloc((size_t)ow * 4 * sizeof(u32)) : NULL;
    for (int y = 0; y < r->h; y++) {
        size_t at = (size_t)y * r->stride;
        int have = at + r->stride <= r->len;
        if (!have) im->opaque = 0; /* rows lost to damage stay transparent */
        u32 *dst = im->px + (size_t)(y >> level) * (size_t)ow;
        if (have) {
            unpack(r, r->data + at, samples);
            convert_row(c, samples, r->w, level ? line : dst);
        }
        if (!level) continue;
        if (have) {
            for (int x = 0; x < r->w; x++) {
                u32 p = line[x], *q = acc + (size_t)(x >> level) * 4;
                q[0] += p >> 24, q[1] += p >> 16 & 255, q[2] += p >> 8 & 255, q[3] += p & 255;
            }
        }
        if ((y & (f - 1)) == f - 1 || y == r->h - 1) {
            u32 rows = (u32)(y & (f - 1)) + 1;
            for (int x = 0; x < ow; x++) {
                u32 n = rows * (u32)(x == ow - 1 ? r->w - (x << level) : f), *q = acc + (size_t)x * 4;
                dst[x] = (q[0] + n / 2) / n << 24 | (q[1] + n / 2) / n << 16 | (q[2] + n / 2) / n << 8 | (q[3] + n / 2) / n;
            }
            memset(acc, 0, (size_t)ow * 4 * sizeof(u32));
        }
    }
    k_free(acc);
    k_free(line);
    k_free(samples);
    return im;
}

/* ---- opacity ------------------------------------------------------------ */

typedef struct Alpha {
    u8 *px;
    int w, h;
} Alpha;

/* The first component of the samples as opacity, through a table. */
static int reduce_alpha(const Raster *r, const u8 lut[256], int level, Alpha *a) {
    int f = 1 << level;
    a->w = shrunk(r->w, level);
    a->h = shrunk(r->h, level);
    a->px = k_try_alloc((size_t)a->w * (size_t)a->h);
    if (!a->px) return 0;
    u8 *samples = k_alloc((size_t)r->w * (size_t)r->n + 16);
    u32 *acc = k_alloc((size_t)a->w * sizeof(u32));
    for (int y = 0; y < r->h; y++) {
        size_t at = (size_t)y * r->stride;
        if (at + r->stride <= r->len) {
            unpack(r, r->data + at, samples);
            for (int x = 0; x < r->w; x++) acc[x >> level] += lut[samples[x * r->n]];
        }
        if ((y & (f - 1)) != f - 1 && y != r->h - 1) continue;
        u32 rows = (u32)(y & (f - 1)) + 1;
        u8 *dst = a->px + (size_t)(y >> level) * (size_t)a->w;
        for (int x = 0; x < a->w; x++) {
            u32 n = rows * (u32)(x == a->w - 1 ? r->w - (x << level) : f);
            dst[x] = (u8)((acc[x] + n / 2) / n);
            acc[x] = 0;
        }
    }
    k_free(acc);
    k_free(samples);
    return 1;
}

static int load_alpha(Doc *d, const Obj *o, int level, int hard, Alpha *a) {
    Raster r = {0};
    int unused, found, ok = 0;
    if (!dims(d, o, &r.w, &r.h)) return 0;
    int bpc = hard ? 1 : (int)obj_int(entry(d, o, "BitsPerComponent", "BPC"), 8);
    if (bpc != 1 && bpc != 2 && bpc != 4 && bpc != 8 && bpc != 16) bpc = 8;
    int full_w = r.w;
    if (decode_samples(d, o, &r, 1, bpc, &unused, &found) && r.n > 0) {
        float dec[2] = {0, 1};
        u8 lut[256];
        int top = top_value(r.bpc);
        get_floats(d, entry(d, o, "Decode", "D"), dec, 2);
        for (int v = 0; v < 256; v++) {
            float t = dec[0] + (float)K_MIN(v, top) / (float)top * (dec[1] - dec[0]);
            t = K_CLAMP(t, 0.0f, 1.0f);
            /* in a stencil 0 is where paint goes */
            lut[v] = (u8)((hard ? 1 - t : t) * 255 + 0.5f);
        }
        while (level && r.w < full_w && shrunk(r.w, level) < shrunk(full_w, level)) level--; /* the file disagreed */
        ok = reduce_alpha(&r, lut, level, a);
    }
    k_free(r.data);
    return ok;
}

static u32 bilinear_alpha(const Alpha *a, int fx, int fy) { /* 8 bits of fraction */
    int x0 = K_CLAMP(fx >> 8, 0, a->w - 1), x1 = K_CLAMP((fx >> 8) + 1, 0, a->w - 1);
    int y0 = K_CLAMP(fy >> 8, 0, a->h - 1), y1 = K_CLAMP((fy >> 8) + 1, 0, a->h - 1);
    const u8 *p = a->px + (size_t)y0 * (size_t)a->w, *q = a->px + (size_t)y1 * (size_t)a->w;
    u32 tx = (u32)(fx & 255), ty = (u32)(fy & 255);
    u32 u = p[x0] * (256 - tx) + p[x1] * tx, v = q[x0] * (256 - tx) + q[x1] * tx;
    return (u * (256 - ty) + v * ty + 32768) >> 16;
}

static u32 mix(u32 a, u32 b, u32 t) {
    u32 rb = ((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8 & 0xFF00FF;
    return rb | (((a >> 8 & 0xFF00FF) * (256 - t) + (b >> 8 & 0xFF00FF) * t) & 0xFF00FF00);
}

static u32 bilinear_color(const KImage *im, int fx, int fy) {
    int x0 = K_CLAMP(fx >> 8, 0, im->w - 1), x1 = K_CLAMP((fx >> 8) + 1, 0, im->w - 1);
    int y0 = K_CLAMP(fy >> 8, 0, im->h - 1), y1 = K_CLAMP((fy >> 8) + 1, 0, im->h - 1);
    const u32 *p = im->px + (size_t)y0 * (size_t)im->w, *q = im->px + (size_t)y1 * (size_t)im->w;
    return mix(mix(p[x0], p[x1], (u32)(fx & 255)), mix(q[x0], q[x1], (u32)(fx & 255)), (u32)(fy & 255));
}

static int map_coord(int i, int from, int to) { return (int)(((2 * (i64)i + 1) * to * 128) / from) - 128; }

/* Undoes the blending with a matte colour (11.6.5.3). */
static u32 unmatte(u32 c, u32 a, u32 matte) {
    u32 out = 0xFF;
    for (int s = 16; s >= 0; s -= 8) {
        int m = (int)(matte >> s & 255), v = m + ((int)(c >> s & 255) - m) * 255 / (int)a;
        out = out << 8 | (u32)K_CLAMP(v, 0, 255);
    }
    return out;
}

/* Applies the opacity at the finer of the two resolutions. Consumes `im`. */
static KImage *combine(KImage *im, const Alpha *a, const u32 *matte) {
    int w = K_MAX(im->w, a->w), h = K_MAX(im->h, a->h);
    int same_c = w == im->w && h == im->h, same_a = w == a->w && h == a->h;
    KImage *out = same_c ? im : k_image_new(w, h);
    if (!out) return im;
    for (int y = 0; y < h; y++) {
        int cy = map_coord(y, h, im->h), ay = map_coord(y, h, a->h);
        u32 *q = out->px + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            u32 c = same_c ? q[x] : bilinear_color(im, map_coord(x, w, im->w), cy);
            u32 v = same_a ? a->px[(size_t)y * (size_t)w + (size_t)x] : bilinear_alpha(a, map_coord(x, w, a->w), ay);
            if (matte && v) c = unmatte(c, v, *matte);
            q[x] = v == 255 ? c : k_scale_px(c, v);
        }
    }
    out->opaque = 0;
    if (!same_c) k_image_free(im);
    return out;
}

/* ---- assembling --------------------------------------------------------- */

/* Level for one of the parts, given the level of the finest one. */
static int part_level(int full, int part, int level) {
    while (level > 0 && part * 2 <= full) {
        full = (full + 1) / 2;
        level--;
    }
    return level;
}

static KImage *stencil_image(Alpha *a) {
    KImage *im = k_image_new(a->w, a->h);
    for (size_t i = 0, n = (size_t)a->w * (size_t)a->h; im && i < n; i++) im->px[i] = a->px[i] * 0x01010101u;
    return im;
}

static KImage *load_picture(Doc *d, const Obj *res, const Obj *o, int level, int full) {
    const Obj *dict = &o->u.st->dict, *cso = entry(d, o, "ColorSpace", "CS");
    const Obj *smask = get(d, dict, "SMask"), *mask = get(d, dict, "Mask");
    Raster r = {0};
    if (!dims(d, o, &r.w, &r.h)) return NULL;
    KArena tmp = {0};
    const ColorSpace *cs = NULL;
    CacheItem *hold = NULL;
    if (cso->type != O_NULL) cs = o->u.st->data ? cs_load(d, &tmp, res, cso) : cs_get(d, res, cso, &hold);
    if (cs && cs->kind == CS_PATTERN) cs = NULL;
    int bpc = (int)obj_int(entry(d, o, "BitsPerComponent", "BPC"), 8), jpx_alpha, found;
    if (bpc != 1 && bpc != 2 && bpc != 4 && bpc != 8 && bpc != 16) bpc = 8;
    KImage *im = NULL;
    Alpha a = {NULL, 0, 0};
    u32 matte = 0;
    int has_matte = 0;
    int want_w = r.w;
    if (decode_samples(d, o, &r, cs ? cs->n : 1, bpc, &jpx_alpha, &found)) {
        int colors = r.n - (jpx_alpha ? 1 : 0), decode_n;
        float decode[MAX_COMPS * 2];
        if (!cs || (found && cs->n != colors)) cs = cs_device(colors);
        if (jpx_alpha && get_int(d, dict, "SMaskInData", 0) == 1) { /* its own opacity channel */
            u8 lut[256];
            Raster ar = r;
            for (int i = 0; i < 256; i++) lut[i] = (u8)i;
            u8 *plane = k_try_alloc((size_t)r.w * (size_t)r.h);
            if (plane) {
                for (size_t i = 0, n = (size_t)r.w * (size_t)r.h; i < n; i++) plane[i] = r.data[i * (size_t)r.n + (size_t)colors];
                ar.data = plane;
                ar.n = 1;
                ar.stride = (size_t)r.w;
                ar.len = ar.stride * (size_t)r.h;
                reduce_alpha(&ar, lut, part_level(full, r.w, level), &a);
                k_free(plane);
            }
        }
        if (jpx_alpha) { /* close the gaps left by the channel */
            for (size_t i = 0, n = (size_t)r.w * (size_t)r.h; i < n; i++)
                memmove(r.data + i * (size_t)colors, r.data + i * (size_t)r.n, (size_t)colors);
            r.n = colors;
            r.stride = (size_t)r.w * (size_t)r.n;
            r.len = r.stride * (size_t)r.h;
        }
        decode_n = get_floats(d, entry(d, o, "Decode", "D"), decode, K_MIN(r.n, MAX_COMPS) * 2);
        Converter *c = k_alloc(sizeof(*c));
        converter_init(c, cs, &r, decode, decode_n);
        if (mask->type == O_ARRAY && r.n <= 4 && mask->n >= (u32)r.n * 2) {
            c->has_key = 1;
            for (int i = 0; i < r.n * 2; i++) {
                i64 v = obj_int(at(d, mask, (u32)i), 0);
                c->key[i] = (int)K_CLAMP(r.bpc == 16 ? v >> 8 : v, -1, 256);
            }
        }
        int own = part_level(full, want_w, level);
        im = reduce_color(&r, c, own);
        k_free(c->decode);
        k_free(c);
    }
    k_free(r.data);
    if (im && !a.px) {
        const Obj *mo = smask->type == O_STREAM ? smask : mask;
        int mw, mh;
        if (dims(d, mo, &mw, &mh)) {
            load_alpha(d, mo, part_level(full, mw, level), mo == mask, &a);
            float m[MAX_COMPS];
            if (mo == smask && cs && get_floats(d, get(d, &mo->u.st->dict, "Matte"), m, MAX_COMPS) >= cs->n) {
                matte = cs_rgb(cs, m);
                has_matte = 1;
            }
        }
    }
    if (im && a.px) im = combine(im, &a, has_matte ? &matte : NULL);
    k_free(a.px);
    k_arena_free(&tmp);
    cache_release(d, hold);
    return im;
}

Image *image_load(Doc *d, const Obj *res, const Obj *o, int level) {
    int w, h;
    if (!image_size(d, o, &w, &h)) return NULL;
    level = K_CLAMP(level, 0, MAX_LEVEL);
    Image *im = k_alloc(sizeof(*im));
    im->stencil = is_stencil(d, o);
    if (im->stencil) {
        Alpha a = {NULL, 0, 0};
        if (load_alpha(d, o, level, 1, &a)) im->im = stencil_image(&a);
        k_free(a.px);
    } else {
        im->im = load_picture(d, res, o, level, w);
    }
    if (im->im) return im;
    k_free(im);
    return NULL;
}

void image_free(void *p) {
    Image *im = p;
    if (!im) return;
    k_image_free(im->im);
    k_free(im);
}

static void *cache_load(Doc *d, const Obj *key, int variant, void *ctx, size_t *size) {
    Image *im = image_load(d, ctx, key, variant);
    /* a third more for the smaller versions made while drawing */
    if (im) *size = (size_t)im->im->w * (size_t)im->im->h * 16 / 3;
    return im;
}

const Image *image_get(Doc *d, const Obj *res, const Obj *o, int level, CacheItem **item) {
    static const CacheOps ops = {cache_load, image_free};
    level = K_CLAMP(level, 0, MAX_LEVEL);
    for (int l = level - 1; l >= 0; l--) {
        const Image *im = cache_peek(d, C_IMAGE, o, l, item);
        if (im) return im;
    }
    return cache_get(d, C_IMAGE, o, level, &ops, (void *)(uintptr_t)res, item);
}
