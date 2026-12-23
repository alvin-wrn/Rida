#include "sfnt.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static volatile LONG next_id;
u8 *(*k_woff2_unpack)(const u8 *d, size_t n, size_t *size);

KFont *k_font_open(const u8 *data, size_t n, int index, int borrow) {
    if (n < 8) return NULL;
    KFont *f = k_alloc(sizeof(*f));
    f->id = (u32)InterlockedIncrement(&next_id);
    f->metrics.ascent = 0.9f;
    f->metrics.descent = 0.25f;
    f->metrics.x_height = 0.5f;
    f->metrics.cap_height = 0.7f;
    f->metrics.underline_pos = 0.1f;
    f->metrics.underline_size = 0.05f;
    f->metrics.weight = 400;
    if (!memcmp(data, "wOFF", 4)) {
        f->owned = k_woff_unpack(data, n, &f->size);
        if (!f->owned) goto fail;
        f->data = f->owned;
    } else if (!memcmp(data, "wOF2", 4)) {
        f->owned = k_woff2_unpack ? k_woff2_unpack(data, n, &f->size) : NULL;
        if (!f->owned) goto fail;
        f->data = f->owned;
    } else if (borrow) {
        f->data = data;
        f->size = n;
    } else {
        f->owned = k_try_alloc(n);
        if (!f->owned) goto fail;
        memcpy(f->owned, data, n);
        f->data = f->owned;
        f->size = n;
    }
    const u8 *d = f->data;
    u32 tag = k_be32(d);
    KFont *ok;
    if (tag == 0x00010000 || tag == 0x4F54544F /* OTTO */ || tag == 0x74727565 /* true */ || tag == 0x74746366 /* ttcf */)
        ok = k_sfnt_open(f, index);
    else if ((d[0] == 0x80 && d[1] == 1) || (d[0] == '%' && d[1] == '!'))
        ok = k_type1_open(f, d, f->size);
    else if (d[0] == 1)
        ok = k_cff_open(f, d, f->size);
    else
        ok = NULL;
    if (ok) return f;
fail:
    k_font_free(f);
    return NULL;
}

void k_font_free(KFont *f) {
    if (!f) return;
    if (f->ops.free) f->ops.free(f);
    if (f->sfnt) k_sfnt_free(f);
    k_free(f->owned);
    k_free(f);
}

int k_font_glyph_count(const KFont *f) { return f->glyphs; }
int k_font_is_cid(const KFont *f) { return f->is_cid; }
const KFontMetrics *k_font_metrics(const KFont *f) { return &f->metrics; }

int k_font_glyph(const KFont *f, u32 cp) {
    const KSfnt *s = f->sfnt;
    if (!s || !s->best_cmap) return 0;
    int g = k_sfnt_cmap_lookup(s->best_cmap, s->best_len, cp);
    if (!g && s->symbol && cp < 0x100) g = k_sfnt_cmap_lookup(s->best_cmap, s->best_len, 0xF000 + cp);
    if (!g && cp == 0xA0) return k_font_glyph(f, ' ');
    if (!g && (cp == 0x2010 || cp == 0x2011 || cp == 0xAD)) return k_font_glyph(f, '-');
    return g;
}

int k_font_glyph_cmap(const KFont *f, int platform, int encoding, u32 code) {
    const KSfnt *s = f->sfnt;
    if (!s) return -1;
    int n = k_t16(s->cmap, 2);
    for (int i = 0; i < n; i++) {
        size_t r = 4 + (size_t)i * 8;
        if (k_t16(s->cmap, r) != platform || k_t16(s->cmap, r + 2) != encoding) continue;
        u32 off = k_t32(s->cmap, r + 4);
        if (off < s->cmap.n) return k_sfnt_cmap_lookup(s->cmap.p + off, s->cmap.n - off, code);
    }
    return -1;
}

int k_font_glyph_by_name(const KFont *f, const char *name) {
    if (f->ops.by_name) return f->ops.by_name(f, name);
    if (!f->sfnt || k_t32(f->sfnt->post, 0) != 0x00020000) return 0;
    KTable post = f->sfnt->post;
    int n = k_t16(post, 32), custom = -1;
    size_t want = strlen(name), at = 34 + (size_t)n * 2;
    for (int i = 0; at < post.n; i++) {
        size_t l = post.p[at];
        if (at + 1 + l > post.n) break;
        if (l == want && !memcmp(post.p + at + 1, name, l)) {
            custom = i;
            break;
        }
        at += 1 + l;
    }
    if (custom < 0) return 0; /* standard names are reachable through the cmap */
    for (int g = 0; g < n; g++)
        if (k_t16(post, 34 + (size_t)g * 2) == custom + 258) return g;
    return 0;
}

int k_font_glyph_by_cid(const KFont *f, int cid) { return f->ops.by_cid ? f->ops.by_cid(f, cid) : cid; }
int k_font_glyph_builtin(const KFont *f, int code) { return f->ops.builtin ? f->ops.builtin(f, code) : 0; }

int k_font_glyph_name(const KFont *f, int g, char *buf, int size) { return f->ops.name ? f->ops.name(f, g, buf, size) : 0; }

float k_font_advance(const KFont *f, int g) {
    const KSfnt *s = f->sfnt;
    if (s && s->nhm > 0) {
        int i = K_CLAMP(g, 0, s->nhm - 1);
        return (float)k_t16(s->hmtx, (size_t)i * 4) / (float)s->units;
    }
    return f->ops.advance ? f->ops.advance(f, g) : 0.5f;
}

float k_font_kern(const KFont *f, int l, int r) {
    const KSfnt *s = f->sfnt;
    if (!s) return 0;
    if (s->npairs) return (float)k_gpos_kern(s, l, r) / (float)s->units;
    /* legacy table: first format 0 horizontal subtable */
    if (!s->kern.n || k_t16(s->kern, 0) != 0 || (k_t16(s->kern, 8) & 0xFF01) != 1) return 0;
    int lo = 0, hi = k_t16(s->kern, 10) - 1;
    u32 key = (u32)l << 16 | (u32)r;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        u32 v = k_t32(s->kern, 18 + (size_t)mid * 6);
        if (v == key) return (float)k_ts16(s->kern, 22 + (size_t)mid * 6) / (float)s->units;
        if (v < key) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

int k_font_outline(const KFont *f, int g, KPath *out) {
    if (g < 0 || (f->glyphs && g >= f->glyphs) || !f->ops.outline) return 0;
    return f->ops.outline(f, g, out);
}
