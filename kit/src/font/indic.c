/*
 * Scripts of India, Khmer and Burmese: what is written is not in the order it is
 * drawn. A syllable is cut out, its base letter found, its parts sorted around
 * it, and after the font has joined what it can, some of them move once more.
 */
#include "ot.h"

enum { C_OTHER, C_CONS, C_VOWEL, C_NUKTA, C_HALANT, C_MATRA, C_SIGN, C_JOINER, C_NONJOINER, C_ACCENT };
enum { /* places around the base, in drawing order */
    P_REPH, P_PRE_M, P_PRE_C, P_BASE, P_AFTER_MAIN, P_ABOVE, P_BEFORE_SUB, P_BELOW, P_AFTER_SUB, P_BEFORE_POST, P_POST, P_AFTER_POST, P_SIGN
};

static int category(u32 cp) {
    if (cp == 0x200D) return C_JOINER;
    if (cp == 0x200C) return C_NONJOINER;
    if (cp == 0x25CC || cp == 0xA0 || cp == 0x2010 || cp == 0xD7) return C_CONS;
    if (cp >= 0xD80 && cp < 0xE00) {
        int o = (int)cp & 0x7F;
        return o <= 3 ? C_SIGN : o >= 5 && o <= 0x16 ? C_VOWEL : o >= 0x1A && o <= 0x46 ? C_CONS : o == 0x4A ? C_HALANT
               : (o >= 0x4F && o <= 0x5F) || o == 0x72 || o == 0x73 ? C_MATRA : C_OTHER;
    }
    if (cp < 0x900 || cp > 0xD7F) return C_OTHER;
    int o = (int)cp & 0x7F, block = (int)(cp & ~0x7Fu);
    if (block == 0xA00 && (o == 0x70 || o == 0x71)) return C_SIGN;
    if (block == 0xA00 && (o == 0x72 || o == 0x73)) return C_CONS;
    if (block == 0xA00 && o == 0x75) return C_MATRA;
    if (block == 0x980 && (o == 0x70 || o == 0x71)) return C_CONS;
    if (block == 0xD00 && o >= 0x7A) return C_VOWEL; /* chillu letters stand alone */
    if (block == 0x900 && o >= 0x72) return o >= 0x78 ? C_CONS : C_VOWEL;
    if (o <= 3) return C_SIGN;
    if (o <= 0x14) return C_VOWEL;
    if (o <= 0x39) return C_CONS;
    if (o == 0x3C) return C_NUKTA;
    if (o == 0x3D || o == 0x50) return C_OTHER;
    if (o == 0x4D) return C_HALANT;
    if (o <= 0x4F) return C_MATRA;
    if (o <= 0x54) return C_ACCENT;
    if (o <= 0x57 || o == 0x62 || o == 0x63) return C_MATRA;
    if (o <= 0x5F) return C_CONS;
    return o <= 0x61 ? C_VOWEL : C_OTHER;
}

static int matra_place(u32 cp) {
    int o = (int)cp & 0x7F, block = (int)(cp & ~0x7Fu), below = (o >= 0x41 && o <= 0x44) || o == 0x62 || o == 0x63;
    switch (block) {
    case 0x900: return o == 0x3F || o == 0x4E ? P_PRE_M : P_AFTER_SUB;
    case 0x980: return o == 0x3F || o == 0x47 || o == 0x48 ? P_PRE_M : below ? P_AFTER_SUB : P_AFTER_POST;
    case 0xA00: return o == 0x3F ? P_PRE_M : P_AFTER_POST;
    case 0xA80: return o == 0x3F ? P_PRE_M : o == 0x45 || o == 0x47 || o == 0x48 ? P_AFTER_SUB : P_AFTER_POST;
    case 0xB00: return o == 0x47 ? P_PRE_M : o == 0x3F || o == 0x56 ? P_AFTER_MAIN : below ? P_AFTER_SUB : P_AFTER_POST;
    case 0xB80: return o >= 0x46 && o <= 0x48 ? P_PRE_M : o == 0x40 ? P_AFTER_SUB : P_AFTER_POST;
    case 0xC00: return o <= 0x42 || (o >= 0x46 && o <= 0x56) || o >= 0x62 ? P_BEFORE_SUB : P_AFTER_SUB;
    case 0xC80: return o < 0x43 || (o >= 0x46 && o <= 0x4D) || o >= 0x62 ? P_BEFORE_SUB : P_AFTER_SUB;
    case 0xD00: return o >= 0x46 && o <= 0x48 ? P_PRE_M : P_AFTER_POST;
    default: return o == 0x59 || o == 0x5B ? P_PRE_M : P_AFTER_SUB; /* Sinhala */
    }
}

/* Vowels with a part at each side of the letter. */
static const u16 splits[][4] = {
    {0x9CB, 0x9C7, 0x9BE, 0}, {0x9CC, 0x9C7, 0x9D7, 0}, {0xB48, 0xB47, 0xB56, 0}, {0xB4B, 0xB47, 0xB3E, 0}, {0xB4C, 0xB47, 0xB57, 0},
    {0xBCA, 0xBC6, 0xBBE, 0}, {0xBCB, 0xBC7, 0xBBE, 0}, {0xBCC, 0xBC6, 0xBD7, 0}, {0xC48, 0xC46, 0xC56, 0}, {0xCC0, 0xCBF, 0xCD5, 0},
    {0xCC7, 0xCC6, 0xCD5, 0}, {0xCC8, 0xCC6, 0xCD6, 0}, {0xCCA, 0xCC6, 0xCC2, 0}, {0xCCB, 0xCC6, 0xCC2, 0xCD5}, {0xD4A, 0xD46, 0xD3E, 0},
    {0xD4B, 0xD47, 0xD3E, 0}, {0xD4C, 0xD46, 0xD57, 0}, {0xDDA, 0xDD9, 0xDCA, 0}, {0xDDC, 0xDD9, 0xDCF, 0}, {0xDDD, 0xDD9, 0xDCF, 0xDCA},
    {0xDDE, 0xDD9, 0xDDF, 0}, {0x17BE, 0x17C1, 0x17BE, 0}, {0x17BF, 0x17C1, 0x17BF, 0}, {0x17C0, 0x17C1, 0x17C0, 0}, {0x17C4, 0x17C1, 0x17C4, 0},
    {0x17C5, 0x17C1, 0x17C5, 0}};

static void split(const KFont *f, KGlyphs *g) {
    for (int i = 0; i < g->n; i++) {
        for (int k = 0; k < K_COUNT(splits); k++) {
            if (splits[k][0] != g->v[i].cp) continue;
            int n = splits[k][3] ? 3 : 2, ok = 1;
            for (int q = 0; q < n; q++) ok &= k_font_glyph(f, splits[k][1 + q]) != 0;
            if (!ok) break;
            KGlyph one = g->v[i];
            for (int q = 1; q < n; q++) K_PUSH(g->v, g->n, g->cap, one);
            memmove(g->v + i + n, g->v + i + 1, (size_t)(g->n - i - n) * sizeof(one));
            for (int q = 0; q < n; q++) {
                g->v[i + q] = one;
                g->v[i + q].cp = splits[k][1 + q];
                g->v[i + q].glyph = k_font_glyph(f, splits[k][1 + q]);
            }
            i += n - 1;
            break;
        }
    }
}

static void move(KGlyph *v, int from, int to) {
    KGlyph one = v[from];
    if (to > from) memmove(v + from, v + from + 1, (size_t)(to - from) * sizeof(one));
    else memmove(v + to + 1, v + to, (size_t)(from - to) * sizeof(one));
    v[to] = one;
}

static void one_cluster(KGlyph *v, int n) {
    int low = v[0].cluster;
    for (int i = 1; i < n; i++) low = K_MIN(low, v[i].cluster);
    for (int i = 0; i < n; i++) v[i].cluster = low;
}

/* ---- India ---------------------------------------------------------------------------- */

void k_indic_plan(KShaper *s) {
    static const struct { const char *tag; u32 mask; } steps[] = {
        {"nukt", M_ALL}, {"akhn", M_ALL}, {"rphf", M_RPHF}, {"rkrf", M_ALL}, {"pref", M_PREF}, {"blwf", M_BLWF}, {"abvf", M_ABVF},
        {"half", M_HALF}, {"pstf", M_PSTF}, {"vatu", M_ALL}, {"cjct", M_ALL}};
    for (int i = 0; i < K_COUNT(steps); i++) {
        const char *k = steps[i].tag;
        ot_add(&s->sub, OT_TAG(k[0], k[1], k[2], k[3]), i + 1, steps[i].mask, 1);
    }
    ot_add(&s->sub, OT_TAG('i', 'n', 'i', 't'), 40, M_WORD, 1);
}

static int end_of(const KGlyph *v, int i, int n) {
    int c = v[i].cat;
    if (c == C_OTHER) return i + 1;
    if (c == C_CONS || c == C_VOWEL) {
        for (i++; i < n;) {
            while (i < n && (v[i].cat == C_NUKTA || (v[i].cat == C_JOINER && i + 1 < n && v[i + 1].cat == C_HALANT))) i++;
            if (i >= n || v[i].cat != C_HALANT) break;
            int k = i + 1;
            while (k < n && (v[k].cat == C_JOINER || v[k].cat == C_NONJOINER)) k++;
            if (k >= n || v[k].cat != C_CONS) {
                i = k;
                break;
            }
            i = k + 1;
        }
    } else {
        i++;
    }
    while (i < n && (v[i].cat == C_MATRA || v[i].cat == C_NUKTA || v[i].cat == C_HALANT || v[i].cat == C_JOINER || v[i].cat == C_NONJOINER)) i++;
    while (i < n && (v[i].cat == C_SIGN || v[i].cat == C_ACCENT)) i++;
    return i;
}

/* Where the font draws a consonant that comes after a halant. */
static int cons_place(const KShaper *s, int halant, int cons) {
    int now[2] = {halant, cons}, old[2] = {cons, halant};
    if (ot_would(&s->sub, M_BLWF, now, 2) || ot_would(&s->sub, M_BLWF, old, 2)) return P_BELOW;
    if (ot_would(&s->sub, M_PSTF, now, 2) || ot_would(&s->sub, M_PSTF, old, 2)) return P_POST;
    if (ot_would(&s->sub, M_PREF, now, 2) || ot_would(&s->sub, M_PREF, old, 2)) return P_POST;
    return P_BASE;
}

static u32 ra_of(int script) {
    return script == K_SCRIPT_SINHALA ? 0xDBB : 0x930 + 0x80 * (u32)(script - K_SCRIPT_DEVANAGARI);
}

static void sort_syllable(const KShaper *s, KGlyph *v, int n) {
    int base = n, reph = 0, limit = 0, below = 0, virama = 0;
    for (int i = 0; i < n; i++)
        if (v[i].cat == C_HALANT) virama = v[i].glyph;
    if (n > 2 && v[0].cp == ra_of(s->script) && v[1].cat == C_HALANT) {
        int explicit_only = s->script == K_SCRIPT_TELUGU || s->script == K_SCRIPT_SINHALA, seq[3] = {v[0].glyph, v[1].glyph, v[2].glyph};
        int joiner = v[2].cat == C_JOINER;
        if (explicit_only ? joiner && (ot_would(&s->sub, M_RPHF, seq, 3) || ot_would(&s->sub, M_RPHF, seq, 2))
                          : v[2].cat != C_JOINER && v[2].cat != C_NONJOINER && ot_would(&s->sub, M_RPHF, seq, 2))
            reph = 1, limit = 2 + explicit_only;
    }
    for (int i = n; i-- > limit;) {
        if (v[i].cat == C_CONS || v[i].cat == C_VOWEL) {
            int place = i > limit && v[i].cat == C_CONS && virama ? cons_place(s, virama, v[i].glyph) : P_BASE;
            v[i].pos = (u8)place;
            base = i;
            if (place != P_BELOW && (place != P_POST || below)) break;
            below |= place == P_BELOW;
        } else if (v[i].cat == C_JOINER && i && v[i - 1].cat == C_HALANT) {
            if (base < n || s->script != K_SCRIPT_SINHALA) break;
        }
    }
    if (base == n) base = limit < n ? limit : 0, reph = reph && base == limit && v[base].cat == C_CONS;
    if (!reph) limit = 0;
    /* places */
    for (int i = 0; i < n; i++) {
        int c = v[i].cat;
        if (i < base) v[i].pos = P_PRE_C;
        else if (i == base) v[i].pos = P_BASE;
        else if (c == C_CONS || c == C_VOWEL) v[i].pos = v[i].pos == P_BASE || !v[i].pos ? P_BELOW : v[i].pos;
        else v[i].pos = P_BASE;
        if (c == C_MATRA) v[i].pos = (u8)matra_place(v[i].cp);
        if (c == C_SIGN || c == C_ACCENT) v[i].pos = P_SIGN;
    }
    if (reph) v[0].pos = v[1].pos = P_REPH;
    if (reph && limit == 3) v[2].pos = P_REPH;
    if (!s->sub.fresh && s->script != K_SCRIPT_SINHALA) { /* older fonts want the halant after the letter it joins */
        for (int i = base + 1; i < n; i++) {
            if (v[i].cat != C_HALANT) continue;
            int j = n - 1;
            while (j > i && v[j].cat != C_CONS) j--;
            if (j > i && v[j].cat == C_CONS) move(v, i, j);
            break;
        }
    }
    int last = P_REPH;
    for (int i = 0; i < n; i++) { /* small signs go with what they follow */
        int c = v[i].cat;
        if (c == C_NUKTA || c == C_HALANT || c == C_JOINER || c == C_NONJOINER) {
            v[i].pos = (u8)last;
            if (c == C_HALANT && last == P_PRE_M)
                for (int j = i; j-- > 0;)
                    if (v[j].pos != P_PRE_M) {
                        v[i].pos = v[j].pos;
                        break;
                    }
        } else if (v[i].pos != P_SIGN) {
            last = v[i].pos;
        }
    }
    for (int i = base + 1, from = base; i < n; i++) { /* and letters after the base own the halant before them */
        if (v[i].cat == C_CONS || v[i].cat == C_VOWEL) {
            for (int j = from + 1; j < i; j++)
                if (v[j].pos < P_SIGN) v[j].pos = v[i].pos;
            from = i;
        } else if (v[i].cat == C_MATRA) {
            from = i;
        }
    }
    int only_post = s->script == K_SCRIPT_TELUGU || s->script == K_SCRIPT_KANNADA;
    for (int i = 0; i < n; i++) {
        KGlyph *a = &v[i];
        a->mask = M_ALL;
        if (a->pos == P_REPH) a->mask |= M_RPHF;
        else if (i < base) a->mask |= M_HALF | (only_post ? 0u : (u32)M_BLWF);
        else if (i > base) a->mask |= M_BLWF | M_ABVF | M_PSTF;
        if (a->cat == C_NONJOINER)
            for (int j = i; j-- > 0;) {
                v[j].mask &= ~(u32)M_HALF;
                if (v[j].cat == C_CONS) break;
            }
    }
    for (int i = base + 1; i + 1 < n; i++) {
        int seq[2] = {v[i].glyph, v[i + 1].glyph};
        if (v[i].cat != C_HALANT && v[i + 1].cat != C_HALANT) continue;
        if (!ot_would(&s->sub, M_PREF, seq, 2)) continue;
        v[i].mask |= M_PREF;
        v[i + 1].mask |= M_PREF;
        break;
    }
    for (int i = 1; i < n; i++) { /* stable sort by place */
        KGlyph one = v[i];
        int k = i;
        for (; k && v[k - 1].pos > one.pos; k--) v[k] = v[k - 1];
        v[k] = one;
    }
    one_cluster(v, n);
}

static int halant(const KGlyph *g) { return g->cat == C_HALANT && !g->ligated && !g->changed; }

static void settle_syllable(const KShaper *s, KGlyphs *g, int a, int e, int word) {
    KGlyph *v = g->v;
    int base = a, simple = s->script == K_SCRIPT_MALAYALAM || s->script == K_SCRIPT_TAMIL;
    while (base < e && v[base].pos < P_BASE) base++;
    if (base > a && (base == e || v[base].pos > P_BASE)) base--;
    /* a vowel drawn first goes right before the letters that joined */
    if (e - a > 1 && base > a && v[a].pos == P_PRE_M) {
        int to = base, ok = 1;
        if (!simple) {
            while (to > a && !halant(&v[to]) && v[to].cat != C_MATRA) to--;
            ok = halant(&v[to]) && v[to].pos != P_PRE_M;
            if (ok && to + 1 < e && v[to + 1].cat == C_JOINER) to++;
            if (ok) to++;
        }
        if (ok) {
            int m = 0;
            while (a + m < e && v[a + m].pos == P_PRE_M) m++;
            for (int k = 0; k < m && to - 1 > a; k++) move(v, a, to - 1);
        }
    }
    /* reph: the r that opens the syllable is drawn over its end */
    int first = a;
    while (first < e && v[first].pos == P_PRE_M) first++;
    if (first < e && v[first].pos == P_REPH && v[first].ligated + v[first].changed && e - a > 1) {
        int to = -1, kind = s->script == K_SCRIPT_BENGALI ? P_AFTER_SUB : s->script == K_SCRIPT_GURMUKHI ? P_BEFORE_SUB
                          : s->script == K_SCRIPT_ORIYA || s->script == K_SCRIPT_MALAYALAM ? P_AFTER_MAIN
                          : s->script == K_SCRIPT_DEVANAGARI || s->script == K_SCRIPT_GUJARATI ? P_BEFORE_POST : P_AFTER_POST;
        base = a;
        while (base < e && v[base].pos < P_BASE) base++;
        if (base == e) base = e - 1;
        if (kind != P_AFTER_POST) {
            int k = first + 1;
            while (k < base && !halant(&v[k])) k++;
            if (k < base) to = k + 1 < base && (v[k + 1].cat == C_JOINER || v[k + 1].cat == C_NONJOINER) ? k + 1 : k;
            if (to < 0 && kind == P_AFTER_MAIN) {
                for (to = base; to + 1 < e && v[to + 1].pos <= P_AFTER_MAIN;) to++;
            } else if (to < 0 && kind == P_AFTER_SUB) {
                for (to = base; to + 1 < e && v[to + 1].pos != P_POST && v[to + 1].pos != P_AFTER_POST && v[to + 1].pos != P_SIGN;) to++;
            }
        }
        if (to < 0) {
            to = e - 1;
            while (to > first && v[to].pos == P_SIGN) to--;
            if (halant(&v[to])) to--;
        }
        if (to > first) move(v, first, to);
    }
    /* a letter after the base that is drawn before it */
    if (s->script == K_SCRIPT_MALAYALAM || s->script == K_SCRIPT_TELUGU)
        for (int i = base + 1; i < e; i++) {
            if (!(v[i].mask & M_PREF)) continue;
            if (v[i].ligated) {
                int to = base;
                if (!simple)
                    while (to > a && v[to - 1].cat != C_MATRA && !halant(&v[to - 1])) to--;
                move(v, i, to);
            }
            break;
        }
    if (word && v[a].pos == P_PRE_M) v[a].mask |= M_WORD;
}

void k_indic_shape(const KShaper *s, KGlyphs *g) {
    split(s->font, g);
    for (int i = 0; i < g->n; i++) {
        g->v[i].cat = (u8)category(g->v[i].cp);
        g->v[i].pos = 0;
    }
    int id = 0;
    for (int i = 0, e; i < g->n; i = e) {
        e = end_of(g->v, i, g->n);
        id++;
        for (int k = i; k < e; k++) g->v[k].syllable = id;
        if (g->v[i].cat != C_OTHER) sort_syllable(s, g->v + i, e - i);
    }
    ot_apply(&s->sub, 0, g);
    for (int i = 0; i < g->n; i++) g->v[i].changed = g->v[i].ligated = 0;
    for (int k = 1; k <= 11; k++) ot_apply(&s->sub, k, g);
    for (int i = 0, e; i < g->n; i = e) {
        for (e = i + 1; e < g->n && g->v[e].syllable == g->v[i].syllable;) e++;
        if (g->v[i].cat != C_OTHER) settle_syllable(s, g, i, e, i == 0 || g->v[i - 1].cat == C_OTHER);
    }
}

/* ---- Khmer and Burmese ------------------------------------------------------------------- */

static int follows(u32 cp, int myanmar) { /* belongs to the syllable that is open */
    if (cp == 0x200C || cp == 0x200D) return 1;
    if (myanmar) return (cp >= 0x102B && cp <= 0x103E) || (cp >= 0x1056 && cp <= 0x1059) || (cp >= 0x105E && cp <= 0x1060) ||
                        (cp >= 0x1062 && cp <= 0x1064) || (cp >= 0x1067 && cp <= 0x106D) || (cp >= 0x1071 && cp <= 0x1074) ||
                        (cp >= 0x1082 && cp <= 0x108D) || cp == 0x108F || (cp >= 0x109A && cp <= 0x109D);
    return (cp >= 0x17B4 && cp <= 0x17D3) || cp == 0x17DD;
}

void k_khmer_order(const KFont *f, KGlyphs *g, int myanmar) {
    u32 stack = myanmar ? 0x1039 : 0x17D2;
    if (!myanmar) { /* the second part keeps the whole vowel's glyph: the font removes the other one */
        for (int i = 0; i < g->n; i++) g->v[i].pos = 0;
        split(f, g);
    }
    for (int i = 0, e; i < g->n; i = e) {
        int kinzi = myanmar && i + 3 < g->n && g->v[i + 1].cp == 0x103A && g->v[i + 2].cp == 0x1039;
        for (e = i + (kinzi ? 4 : 1); e < g->n && (follows(g->v[e].cp, myanmar) || g->v[e - 1].cp == stack);) e++;
        KGlyph *v = g->v + i;
        int n = e - i, base = kinzi ? 3 : 0;
        for (int k = 0; k < n; k++) {
            u32 cp = v[k].cp;
            v[k].syllable = i + 1;
            v[k].pos = P_AFTER_SUB;
            if (k == base) v[k].pos = P_BASE;
            else if (k < base) v[k].pos = P_AFTER_MAIN;
            else if (myanmar && cp == 0x103C) v[k].pos = P_PRE_C;
            else if (myanmar ? cp == 0x1031 || cp == 0x1084 : cp >= 0x17C1 && cp <= 0x17C3) v[k].pos = P_PRE_M;
            else if (!myanmar && cp == 0x17D2 && k + 1 < n && v[k + 1].cp == 0x179A) {
                v[k].pos = v[k + 1].pos = P_PRE_C; /* ro under the letter is drawn before it */
                v[k + 1].syllable = i + 1;
                for (int q = k + 2; q < n; q++) v[q].mask |= M_CFAR;
                k++;
            }
        }
        for (int k = 1; k < n; k++) {
            KGlyph one = v[k];
            int q = k;
            for (; q && v[q - 1].pos > one.pos; q--) v[q] = v[q - 1];
            v[q] = one;
        }
        one_cluster(v, n);
    }
}