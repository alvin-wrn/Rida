/* Standard ligatures ('liga', 'rlig') and vertical forms ('vert') from GSUB. */
#include "sfnt.h"

static int coverage(KTable t, size_t at, int g) {
    int fmt = k_t16(t, at), lo = 0, hi = k_t16(t, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        size_t r = at + 4 + (size_t)mid * (fmt == 1 ? 2 : 6);
        int a = k_t16(t, r), b = fmt == 1 ? a : k_t16(t, r + 2);
        if (g < a) hi = mid - 1;
        else if (g > b) lo = mid + 1;
        else return fmt == 1 ? mid : k_t16(t, r + 4) + g - a;
    }
    return -1;
}

void k_gsub_init(KSfnt *s) {
    KTable t = s->gsub;
    if (t.n < 10) return;
    size_t feats = (size_t)k_t16(t, 6), looks = (size_t)k_t16(t, 8);
    int nf = k_t16(t, feats), nl = k_t16(t, looks);
    u8 *seen = k_alloc((size_t)nl + 1); /* bit 0: used by ligatures, bit 1: by vertical forms */
    for (int i = 0; i < nf; i++) {
        size_t r = feats + 2 + (size_t)i * 6;
        u32 tag = k_t32(t, r);
        int vert = tag == 0x76657274; /* 'vert' */
        if (!vert && tag != 0x6C696761 && tag != 0x726C6967) continue; /* 'liga' 'rlig' */
        size_t f = feats + (size_t)k_t16(t, r + 4);
        int n = k_t16(t, f + 2);
        for (int k = 0; k < n; k++) {
            int l = k_t16(t, f + 4 + (size_t)k * 2);
            if (l >= nl || (seen[l] >> vert & 1)) continue;
            seen[l] |= (u8)(1 << vert);
            size_t lk = looks + (size_t)k_t16(t, looks + 2 + (size_t)l * 2);
            int type = k_t16(t, lk), ns = k_t16(t, lk + 4);
            for (int j = 0; j < ns; j++) {
                size_t sub = lk + (size_t)k_t16(t, lk + 6 + (size_t)j * 2);
                int ty = type;
                if (ty == 7) {
                    ty = k_t16(t, sub + 2);
                    sub += k_t32(t, sub + 4);
                }
                if (sub + 6 >= t.n) continue;
                if (vert && ty == 1) K_PUSH(s->vert_lookups, s->nverts, s->cverts, (int)sub);
                if (!vert && ty == 4) K_PUSH(s->liga_lookups, s->nligas, s->cligas, (int)sub);
            }
        }
    }
    k_free(seen);
}

int k_font_ligature(const KFont *f, const int *g, int n, int *used) {
    const KSfnt *s = f->sfnt;
    if (!s || n < 2) return 0;
    KTable t = s->gsub;
    for (int i = 0; i < s->nligas; i++) {
        size_t p = (size_t)s->liga_lookups[i];
        int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g[0]);
        if (cov < 0 || cov >= k_t16(t, p + 4)) continue;
        size_t set = p + (size_t)k_t16(t, p + 6 + (size_t)cov * 2);
        int count = k_t16(t, set);
        for (int k = 0; k < count; k++) { /* longest first, by convention of the format */
            size_t lig = set + (size_t)k_t16(t, set + 2 + (size_t)k * 2);
            int parts = k_t16(t, lig + 2), ok = parts >= 2 && parts <= n;
            for (int c = 1; ok && c < parts; c++) ok = k_t16(t, lig + 2 + (size_t)c * 2) == g[c];
            if (!ok) continue;
            *used = parts;
            return k_t16(t, lig);
        }
    }
    return 0;
}

int k_font_vertical(const KFont *f, int g) {
    const KSfnt *s = f->sfnt;
    for (int i = 0; s && i < s->nverts; i++) {
        KTable t = s->gsub;
        size_t p = (size_t)s->vert_lookups[i];
        int cov = coverage(t, p + (size_t)k_t16(t, p + 2), g);
        if (cov < 0) continue;
        if (k_t16(t, p) == 1) return (g + k_t16(t, p + 4)) & 0xFFFF;
        if (cov < k_t16(t, p + 4)) return k_t16(t, p + 6 + (size_t)cov * 2);
    }
    return g;
}
