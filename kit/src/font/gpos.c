/* Pair kerning from the GPOS table (lookup type 2, and 9 wrapping it). */
#include "sfnt.h"

static int coverage(KTable t, size_t at, int g) {
    int fmt = k_t16(t, at), lo = 0, hi = k_t16(t, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (fmt == 1) {
            int v = k_t16(t, at + 4 + (size_t)mid * 2);
            if (v == g) return mid;
            if (v < g) lo = mid + 1;
            else hi = mid - 1;
        } else {
            size_t r = at + 4 + (size_t)mid * 6;
            if (g < k_t16(t, r)) hi = mid - 1;
            else if (g > k_t16(t, r + 2)) lo = mid + 1;
            else return k_t16(t, r + 4) + g - k_t16(t, r);
        }
    }
    return -1;
}

static int class_of(KTable t, size_t at, int g) {
    if (k_t16(t, at) == 1) {
        int first = k_t16(t, at + 2), n = k_t16(t, at + 4);
        return g >= first && g < first + n ? k_t16(t, at + 6 + (size_t)(g - first) * 2) : 0;
    }
    int lo = 0, hi = k_t16(t, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        size_t r = at + 4 + (size_t)mid * 6;
        if (g < k_t16(t, r)) hi = mid - 1;
        else if (g > k_t16(t, r + 2)) lo = mid + 1;
        else return k_t16(t, r + 4);
    }
    return 0;
}

static int popcount(int v) {
    int n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

/* Offset of XAdvance inside a value record, or -1. */
static int advance_at(int fmt) { return fmt & 4 ? popcount(fmt & 3) * 2 : -1; }

void k_gpos_init(KSfnt *s) {
    KTable t = s->gpos;
    if (t.n < 10) return;
    size_t feats = (size_t)k_t16(t, 6), looks = (size_t)k_t16(t, 8);
    int nf = k_t16(t, feats), nl = k_t16(t, looks);
    u8 *seen = k_alloc((size_t)nl + 1);
    for (int i = 0; i < nf; i++) {
        size_t r = feats + 2 + (size_t)i * 6;
        if (k_t32(t, r) != 0x6B65726E) continue; /* 'kern' */
        size_t f = feats + (size_t)k_t16(t, r + 4);
        int n = k_t16(t, f + 2);
        for (int k = 0; k < n; k++) {
            int l = k_t16(t, f + 4 + (size_t)k * 2);
            if (l >= nl || seen[l]) continue;
            seen[l] = 1;
            size_t lk = looks + (size_t)k_t16(t, looks + 2 + (size_t)l * 2);
            int type = k_t16(t, lk), ns = k_t16(t, lk + 4);
            for (int j = 0; j < ns; j++) {
                size_t sub = lk + (size_t)k_t16(t, lk + 6 + (size_t)j * 2);
                int ty = type;
                if (ty == 9) {
                    ty = k_t16(t, sub + 2);
                    sub += k_t32(t, sub + 4);
                }
                if (ty == 2 && sub + 10 < t.n) K_PUSH(s->pair_lookups, s->npairs, s->cpairs, (int)sub);
            }
        }
    }
    k_free(seen);
}

int k_gpos_kern(const KSfnt *s, int l, int r) {
    KTable t = s->gpos;
    for (int i = 0; i < s->npairs; i++) {
        size_t p = (size_t)s->pair_lookups[i];
        int cov = coverage(t, p + (size_t)k_t16(t, p + 2), l);
        if (cov < 0) continue;
        int f1 = k_t16(t, p + 4), f2 = k_t16(t, p + 6), at = advance_at(f1);
        size_t size = (size_t)(popcount(f1) + popcount(f2)) * 2;
        if (k_t16(t, p) == 1) {
            size_t set = p + (size_t)k_t16(t, p + 10 + (size_t)cov * 2);
            int lo = 0, hi = k_t16(t, set) - 1;
            while (lo <= hi) {
                int mid = (lo + hi) / 2;
                size_t rec = set + 2 + (size_t)mid * (size + 2);
                int g = k_t16(t, rec);
                if (g == r) return at < 0 ? 0 : k_ts16(t, rec + 2 + (size_t)at);
                if (g < r) lo = mid + 1;
                else hi = mid - 1;
            }
        } else {
            int c1 = class_of(t, p + (size_t)k_t16(t, p + 8), l), c2 = class_of(t, p + (size_t)k_t16(t, p + 10), r);
            int n1 = k_t16(t, p + 12), n2 = k_t16(t, p + 14);
            if (c1 < n1 && c2 < n2) return at < 0 ? 0 : k_ts16(t, p + 16 + (size_t)(c1 * n2 + c2) * size + (size_t)at);
        }
    }
    return 0;
}
