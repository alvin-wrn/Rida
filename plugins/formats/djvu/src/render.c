/*
 * Scales the layers of a page to device pixels and puts them together. Every
 * device pixel averages the exact area it covers (at least one source pixel
 * wide, which makes enlargement linear), so small text stays gray, not broken.
 */
#include "djvu.h"

/* The source pixels a..b under a device pixel, in 1/256ths of a pixel. */
typedef struct Span { int x0, x1; } Span;

static void make_spans(Span *s, int n, double start, double step, int limit, int clamp) {
    double half = (step > 1 ? step : 1) / 2;
    for (int i = 0; i < n; i++) {
        double c = start + (i + 0.5) * step, a = (c - half) * 256 + 0.5, b = (c + half) * 256 + 0.5, top = limit * 256.0;
        if (clamp) { /* outside of the layer its border goes on */
            if (a > top - 256) a = top - 256;
            if (b < 256) b = 256;
        }
        s[i].x0 = (int)K_CLAMP(a, 0, top);
        s[i].x1 = (int)K_CLAMP(b, 0, top);
    }
}

/* ---- one bit per pixel ---------------------------------------------------- */

typedef struct BitRow {
    u64 *word; /* leftmost pixel in the top bit; one spare at the end */
    u32 *before; /* set bits before each word */
    int n;
} BitRow;

static int load_row(BitRow *r, const u8 *src) {
    u32 count = 0;
    for (int i = 0; i < r->n; i++, src += 8) {
        u64 v;
        memcpy(&v, src, 8);
        r->before[i] = count;
        if (v) {
            v = __builtin_bswap64(v);
            count += (u32)__builtin_popcountll(v);
        }
        r->word[i] = v;
    }
    r->before[r->n] = count;
    return count != 0;
}

/* Ink left of x, both in 1/256ths. */
static inline u32 ink_before(const BitRow *r, int x) {
    int i = x >> 14, bit = x >> 8 & 63;
    u32 v = r->before[i];
    u64 w = r->word[i];
    if (!w) return v * 256;
    if (bit) v += (u32)__builtin_popcountll(w >> (64 - bit));
    return v * 256 + (u32)(w << bit >> 63) * (u32)(x & 255);
}

/* ---- colour layers -------------------------------------------------------- */

/* Averages a layer into `n` device pixels of one row; `acc` has 3 floats each. */
static void layer_row(const Pix *im, const Span *cols, Span rows, int n, float *acc) {
    memset(acc, 0, (size_t)n * 3 * sizeof(float));
    for (int y = rows.x0 >> 8; y << 8 < rows.x1; y++) {
        const u32 *src = im->px + (size_t)y * (size_t)im->w;
        int wy = K_MIN(rows.x1, (y + 1) << 8) - K_MAX(rows.x0, y << 8);
        for (int i = 0; i < n; i++) {
            Span c = cols[i];
            int a = c.x0 >> 8, b = (c.x1 - 1) >> 8;
            u32 first = src[a], wa = (u32)(K_MIN(c.x1, (a + 1) << 8) - c.x0);
            u32 rb = 0, r = (first >> 16 & 255) * wa, g = (first >> 8 & 255) * wa, bl = (first & 255) * wa;
            if (b > a) {
                u32 last = src[b], wb = (u32)(c.x1 - (b << 8)), sg = 0;
                u32 sr = 0;
                for (int x = a + 1; x < b; x++) {
                    u32 p = src[x];
                    sr += p >> 16 & 255, sg += p >> 8 & 255, rb += p & 255;
                }
                r += sr * 256 + (last >> 16 & 255) * wb;
                g += sg * 256 + (last >> 8 & 255) * wb;
                bl += rb * 256 + (last & 255) * wb;
            }
            acc[i * 3] += (float)r * (float)wy;
            acc[i * 3 + 1] += (float)g * (float)wy;
            acc[i * 3 + 2] += (float)bl * (float)wy;
        }
    }
    float ky = 1.0f / (float)(rows.x1 - rows.x0);
    for (int i = 0; i < n; i++) {
        float k = ky / (float)(cols[i].x1 - cols[i].x0);
        for (int j = 0; j < 3; j++) acc[i * 3 + j] *= k;
    }
}

typedef struct Layer {
    const Pix *im;
    Span *cols, *rows;
    float *acc;
} Layer;

static void layer_init(Layer *l, const Pix *im, const Page *p, double x0, double y0, double step, int w, int h) {
    l->im = im->px ? im : NULL;
    if (!l->im) return;
    double red = im->red, top = p->h - red * im->h; /* anchored at the bottom left */
    l->cols = k_alloc((size_t)w * sizeof(Span));
    l->rows = k_alloc((size_t)h * sizeof(Span));
    l->acc = k_alloc((size_t)w * 3 * sizeof(float));
    make_spans(l->cols, w, x0 / red, step / red, im->w, 1);
    make_spans(l->rows, h, (y0 - top) / red, step / red, im->h, 1);
}

static void layer_done(Layer *l) { k_free(l->cols), k_free(l->rows), k_free(l->acc); }

static inline u32 pack(float r, float g, float b) {
    return 0xFF000000 | (u32)(r + 0.5f) << 16 | (u32)(g + 0.5f) << 8 | (u32)(b + 0.5f);
}

/* ---- the page ------------------------------------------------------------ */

/* Coverage of ink with a palette, whose colours have to be averaged too. */
static void inked_row(const Page *p, const Span *cols, int y, int wy, int n, float *cover, float *acc) {
    const u8 *bits = p->mask + (size_t)y * p->stride;
    const u16 *ink = p->ink + (size_t)y * (size_t)p->w;
    for (int i = 0; i < n; i++) {
        for (int x = cols[i].x0 >> 8; x << 8 < cols[i].x1; x++) {
            if (!(bits[x >> 3] >> (7 - (x & 7)) & 1)) continue;
            float k = (float)((K_MIN(cols[i].x1, (x + 1) << 8) - K_MAX(cols[i].x0, x << 8)) * wy);
            u32 c = p->palette[ink[x]];
            cover[i] += k;
            acc[i * 3] += k * (float)(c >> 16 & 255);
            acc[i * 3 + 1] += k * (float)(c >> 8 & 255);
            acc[i * 3 + 2] += k * (float)(c & 255);
        }
    }
}

void page_paint(const Page *p, double x0, double y0, double step, int w, int h, u32 *px, int stride,
                const volatile long *cancel) {
    /* Only device pixels whose centre is on the page. */
    int i0 = 0, i1 = w, j0 = 0, j1 = h;
    while (i0 < i1 && x0 + (i0 + 0.5) * step < 0) i0++;
    while (i1 > i0 && x0 + (i1 - 0.5) * step >= p->w) i1--;
    while (j0 < j1 && y0 + (j0 + 0.5) * step < 0) j0++;
    while (j1 > j0 && y0 + (j1 - 0.5) * step >= p->h) j1--;
    if (i0 >= i1 || j0 >= j1) return;
    x0 += i0 * step, y0 += j0 * step;
    w = i1 - i0, h = j1 - j0;
    px += (ptrdiff_t)j0 * stride + i0;

    Layer bg = {0}, fg = {0};
    BitRow bits = {0};
    Span *cols = NULL, *rows = NULL;
    float *cover = NULL, *inks = NULL;
    layer_init(&bg, &p->bg, p, x0, y0, step, w, h);
    if (p->mask) {
        layer_init(&fg, &p->fg, p, x0, y0, step, w, h);
        cols = k_alloc((size_t)w * sizeof(Span));
        rows = k_alloc((size_t)h * sizeof(Span));
        cover = k_alloc((size_t)w * sizeof(float));
        make_spans(cols, w, x0, step, p->w, 0);
        make_spans(rows, h, y0, step, p->h, 0);
        bits.n = (int)(p->stride / 8);
        bits.word = k_alloc(((size_t)bits.n + 1) * 8);
        bits.before = k_alloc(((size_t)bits.n + 1) * 4);
        if (p->ink && !fg.im) inks = k_alloc((size_t)w * 3 * sizeof(float));
    }
    double box = (step > 1 ? step : 1) * 256;
    float whole = (float)(1 / (box * box));
    u32 flat = p->ncolors ? p->palette[0] : 0xFF000000;
    for (int j = 0; j < h; j++) {
        if (cancel && *cancel) break;
        u32 *out = px + (ptrdiff_t)j * stride;
        if (bg.im) {
            layer_row(bg.im, bg.cols, bg.rows[j], w, bg.acc);
            for (int i = 0; i < w; i++) out[i] = pack(bg.acc[i * 3], bg.acc[i * 3 + 1], bg.acc[i * 3 + 2]);
        }
        if (!p->mask) continue;
        int any = 0;
        memset(cover, 0, (size_t)w * sizeof(float));
        if (inks) memset(inks, 0, (size_t)w * 3 * sizeof(float));
        for (int y = rows[j].x0 >> 8; y << 8 < rows[j].x1; y++) {
            int wy = K_MIN(rows[j].x1, (y + 1) << 8) - K_MAX(rows[j].x0, y << 8);
            if (!load_row(&bits, p->mask + (size_t)y * p->stride)) continue;
            any = 1;
            if (inks) {
                inked_row(p, cols, y, wy, w, cover, inks);
                continue;
            }
            int last_x = -1;
            u32 last = 0;
            for (int i = 0; i < w; i++) { /* neighbours share a border when reducing */
                u32 a = cols[i].x0 == last_x ? last : ink_before(&bits, cols[i].x0), b = ink_before(&bits, cols[i].x1);
                last_x = cols[i].x1, last = b;
                cover[i] += (float)((b - a) * (u32)wy);
            }
        }
        if (!any) continue;
        if (fg.im) layer_row(fg.im, fg.cols, fg.rows[j], w, fg.acc);
        for (int i = 0; i < w; i++) {
            float a = cover[i] * whole;
            if (a < 1.0f / 512) continue;
            if (a > 1) a = 1;
            float r = (float)(flat >> 16 & 255), g = (float)(flat >> 8 & 255), b = (float)(flat & 255), k = 1 - a;
            if (fg.im) r = fg.acc[i * 3], g = fg.acc[i * 3 + 1], b = fg.acc[i * 3 + 2];
            else if (inks) r = inks[i * 3] / cover[i], g = inks[i * 3 + 1] / cover[i], b = inks[i * 3 + 2] / cover[i];
            u32 under = out[i];
            out[i] = pack((float)(under >> 16 & 255) * k + r * a, (float)(under >> 8 & 255) * k + g * a,
                          (float)(under & 255) * k + b * a);
        }
    }
    layer_done(&bg), layer_done(&fg);
    k_free(cols), k_free(rows), k_free(cover), k_free(inks), k_free(bits.word), k_free(bits.before);
}
