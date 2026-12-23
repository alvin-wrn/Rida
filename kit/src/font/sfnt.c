/* sfnt container: directory, metrics and character maps. */
#include "sfnt.h"

static KTable table(const KFont *f, size_t dir, const char *tag) {
    KTable t = {NULL, 0};
    int n = k_be16(f->data + dir + 4);
    for (int i = 0; i < n; i++) {
        size_t r = dir + 12 + (size_t)i * 16;
        if (r + 16 > f->size) break;
        if (memcmp(f->data + r, tag, 4)) continue;
        size_t off = k_be32(f->data + r + 8), len = k_be32(f->data + r + 12);
        if (off >= f->size) break;
        t.p = f->data + off;
        t.n = K_MIN(len, f->size - off);
        break;
    }
    return t;
}

int k_sfnt_cmap_lookup(const u8 *p, size_t n, u32 cp) {
    KTable t = {p, n};
    switch (k_t16(t, 0)) {
    case 0: return cp < 256 && 6 + cp < n ? p[6 + cp] : 0;
    case 4: {
        if (cp > 0xFFFF) return 0;
        size_t seg = (size_t)k_t16(t, 6) / 2, lo = 0, hi = seg;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if ((u32)k_t16(t, 14 + mid * 2) < cp) lo = mid + 1;
            else hi = mid;
        }
        if (lo == seg) return 0;
        u32 start = (u32)k_t16(t, 16 + seg * 2 + lo * 2);
        if (cp < start) return 0;
        int delta = k_t16(t, 16 + seg * 4 + lo * 2);
        size_t ro_at = 16 + seg * 6 + lo * 2;
        int ro = k_t16(t, ro_at);
        if (!ro) return (int)((cp + (u32)delta) & 0xFFFF);
        int g = k_t16(t, ro_at + (size_t)ro + (cp - start) * 2);
        return g ? (g + delta) & 0xFFFF : 0;
    }
    case 6: {
        u32 first = (u32)k_t16(t, 6), count = (u32)k_t16(t, 8);
        return cp >= first && cp - first < count ? k_t16(t, 10 + (size_t)(cp - first) * 2) : 0;
    }
    case 10: {
        u32 first = k_t32(t, 12), count = k_t32(t, 16);
        return cp >= first && cp - first < count ? k_t16(t, 20 + (size_t)(cp - first) * 2) : 0;
    }
    case 12:
    case 13: {
        size_t lo = 0, hi = k_t32(t, 12);
        while (lo < hi) {
            size_t mid = (lo + hi) / 2, r = 16 + mid * 12;
            u32 a = k_t32(t, r), b = k_t32(t, r + 4);
            if (cp < a) hi = mid;
            else if (cp > b) lo = mid + 1;
            else return (int)(k_t32(t, r + 8) + (k_t16(t, 0) == 12 ? cp - a : 0));
        }
        return 0;
    }
    }
    return 0;
}

static void choose_cmap(KSfnt *s) {
    int best = -1, n = k_t16(s->cmap, 2);
    for (int i = 0; i < n; i++) {
        size_t r = 4 + (size_t)i * 8;
        int p = k_t16(s->cmap, r), e = k_t16(s->cmap, r + 2), score;
        u32 off = k_t32(s->cmap, r + 4);
        if ((u64)off + 4 > s->cmap.n) continue;
        if (p == 3 && e == 10) score = 5;
        else if (p == 0 && (e == 4 || e == 6)) score = 4;
        else if (p == 3 && e == 1) score = 3;
        else if (p == 0 && e != 5) score = 2;
        else if (p == 3 && e == 0) score = 1;
        else if (p == 1) score = 0;
        else continue;
        if (score <= best) continue;
        best = score;
        s->symbol = p == 3 && e == 0;
        s->best_cmap = s->cmap.p + off;
        s->best_len = s->cmap.n - off;
    }
}

KFont *k_sfnt_open(KFont *f, int index) {
    size_t dir = 0;
    if (k_be32(f->data) == 0x74746366) {
        if (f->size < 16 || index < 0 || (u32)index >= k_be32(f->data + 8) || 16 + (size_t)index * 4 > f->size) return NULL;
        dir = k_be32(f->data + 12 + index * 4);
    }
    if (dir + 12 > f->size) return NULL;
    KSfnt *s = k_alloc(sizeof(*s));
    f->sfnt = s;
    KTable head = table(f, dir, "head"), hhea = table(f, dir, "hhea"), maxp = table(f, dir, "maxp"), os2 = table(f, dir, "OS/2");
    s->cmap = table(f, dir, "cmap");
    s->glyf = table(f, dir, "glyf");
    s->loca = table(f, dir, "loca");
    s->hmtx = table(f, dir, "hmtx");
    s->kern = table(f, dir, "kern");
    s->gpos = table(f, dir, "GPOS");
    s->gsub = table(f, dir, "GSUB");
    s->gdef = table(f, dir, "GDEF");
    s->math = table(f, dir, "MATH");
    s->post = table(f, dir, "post");
    s->cff = table(f, dir, "CFF ");
    s->units = k_t16(head, 18);
    if (s->units < 16) s->units = 1000;
    s->long_loca = k_t16(head, 50);
    f->glyphs = k_t16(maxp, 4);
    s->nhm = K_MIN(k_t16(hhea, 34), (int)(s->hmtx.n / 4));
    if (!f->glyphs && s->loca.n) f->glyphs = (int)(s->loca.n / (s->long_loca ? 4 : 2)) - 1;
    choose_cmap(s);
    k_gpos_init(s);
    k_gsub_init(s);

    float u = (float)s->units;
    KFontMetrics *m = &f->metrics;
    if (hhea.n) {
        m->ascent = (float)k_ts16(hhea, 4) / u;
        m->descent = -(float)k_ts16(hhea, 6) / u;
        m->line_gap = (float)k_ts16(hhea, 8) / u;
    }
    if (os2.n >= 78) {
        m->weight = k_t16(os2, 4);
        m->italic = k_t16(os2, 62) & 1;
        if (k_t16(os2, 62) & 0x80 || !hhea.n || (m->ascent == 0 && m->descent == 0)) { /* USE_TYPO_METRICS */
            m->ascent = (float)k_ts16(os2, 68) / u;
            m->descent = -(float)k_ts16(os2, 70) / u;
            m->line_gap = (float)k_ts16(os2, 72) / u;
        }
        if (os2.n >= 90 && k_t16(os2, 0) >= 2) {
            if (k_ts16(os2, 86) > 0) m->x_height = (float)k_ts16(os2, 86) / u;
            if (k_ts16(os2, 88) > 0) m->cap_height = (float)k_ts16(os2, 88) / u;
        }
    }
    if (s->post.n >= 12 && k_ts16(s->post, 10) > 0) {
        m->underline_pos = -(float)k_ts16(s->post, 8) / u;
        m->underline_size = (float)k_ts16(s->post, 10) / u;
    }
    if (s->cff.n) return k_cff_open(f, s->cff.p, s->cff.n);
    if (!s->glyf.n || !s->loca.n) return NULL;
    f->ops.outline = k_glyf_outline;
    return f;
}

void k_sfnt_free(KFont *f) {
    k_free(f->sfnt->pair_lookups);
    k_free(f->sfnt->liga_lookups);
    k_free(f->sfnt->vert_lookups);
    k_free(f->sfnt);
    f->sfnt = NULL;
}
