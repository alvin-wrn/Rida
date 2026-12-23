/*
 * Turns characters into placed glyphs with what the font says for their script:
 * joining forms, ligatures, marks over their letters, optional features.
 */
#include "ot.h"

static const struct { u32 lo, hi; u8 script; } ranges[] = {
    {0x41, 0x5A, K_SCRIPT_LATIN}, {0x61, 0x7A, K_SCRIPT_LATIN}, {0xAA, 0xAA, K_SCRIPT_LATIN}, {0xBA, 0xBA, K_SCRIPT_LATIN},
    {0xC0, 0x2AF, K_SCRIPT_LATIN}, {0x370, 0x3FF, K_SCRIPT_GREEK}, {0x400, 0x52F, K_SCRIPT_CYRILLIC}, {0x591, 0x5FF, K_SCRIPT_HEBREW},
    {0x600, 0x6FF, K_SCRIPT_ARABIC}, {0x700, 0x74F, K_SCRIPT_SYRIAC}, {0x750, 0x77F, K_SCRIPT_ARABIC}, {0x7C0, 0x7FF, K_SCRIPT_NKO},
    {0x860, 0x86F, K_SCRIPT_SYRIAC}, {0x870, 0x8FF, K_SCRIPT_ARABIC}, {0x900, 0x963, K_SCRIPT_DEVANAGARI},
    {0x966, 0x97F, K_SCRIPT_DEVANAGARI}, {0x980, 0x9FF, K_SCRIPT_BENGALI}, {0xA00, 0xA7F, K_SCRIPT_GURMUKHI},
    {0xA80, 0xAFF, K_SCRIPT_GUJARATI}, {0xB00, 0xB7F, K_SCRIPT_ORIYA}, {0xB80, 0xBFF, K_SCRIPT_TAMIL}, {0xC00, 0xC7F, K_SCRIPT_TELUGU},
    {0xC80, 0xCFF, K_SCRIPT_KANNADA}, {0xD00, 0xD7F, K_SCRIPT_MALAYALAM}, {0xD80, 0xDFF, K_SCRIPT_SINHALA}, {0xE01, 0xE5B, K_SCRIPT_THAI},
    {0xE81, 0xEDF, K_SCRIPT_LAO}, {0xF00, 0xFFF, K_SCRIPT_TIBETAN}, {0x1000, 0x109F, K_SCRIPT_MYANMAR}, {0x10A0, 0x10FF, K_SCRIPT_OTHER},
    {0x1100, 0x11FF, K_SCRIPT_CJK}, {0x1200, 0x139F, K_SCRIPT_OTHER}, {0x1780, 0x17FF, K_SCRIPT_KHMER}, {0x19E0, 0x19FF, K_SCRIPT_KHMER},
    {0x1C80, 0x1C8F, K_SCRIPT_CYRILLIC}, {0x1E00, 0x1EFF, K_SCRIPT_LATIN}, {0x1F00, 0x1FFF, K_SCRIPT_GREEK}, {0x2C60, 0x2C7F, K_SCRIPT_LATIN},
    {0x2DE0, 0x2DFF, K_SCRIPT_CYRILLIC}, {0x2E80, 0x9FFF, K_SCRIPT_CJK}, {0xA640, 0xA69F, K_SCRIPT_CYRILLIC}, {0xA720, 0xA7FF, K_SCRIPT_LATIN},
    {0xA8E0, 0xA8FF, K_SCRIPT_DEVANAGARI}, {0xAA60, 0xAA7F, K_SCRIPT_MYANMAR}, {0xAC00, 0xD7FF, K_SCRIPT_CJK}, {0xF900, 0xFAFF, K_SCRIPT_CJK},
    {0xFB00, 0xFB06, K_SCRIPT_LATIN}, {0xFB1D, 0xFB4F, K_SCRIPT_HEBREW}, {0xFB50, 0xFDFF, K_SCRIPT_ARABIC}, {0xFE70, 0xFEFE, K_SCRIPT_ARABIC},
    {0xFF21, 0xFF3A, K_SCRIPT_LATIN}, {0xFF41, 0xFF5A, K_SCRIPT_LATIN}, {0xFF66, 0xFFDC, K_SCRIPT_CJK}, {0x20000, 0x3FFFD, K_SCRIPT_CJK}};

KScript k_script_of(u32 cp) {
    int lo = 0, hi = K_COUNT(ranges) - 1;
    if (cp == 0x640 || cp == 0x60C || cp == 0x61B || cp == 0x61F || cp == 0x3000) return K_SCRIPT_COMMON;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (cp < ranges[mid].lo) hi = mid - 1;
        else if (cp > ranges[mid].hi) lo = mid + 1;
        else return (KScript)ranges[mid].script;
    }
    return cp >= 0x10800 && cp < 0x1F000 ? K_SCRIPT_OTHER : K_SCRIPT_COMMON;
}

static void tags_of(int script, u32 v[6]) {
    static const char *const names[] = {
        "latn", "latn", "grek", "cyrl", "kana", "hebr", "arab", "syrc", "nko ", "dev2deva", "bng2beng", "gur2guru", "gjr2gujr", "ory2orya",
        "tml2taml", "tel2telu", "knd2knda", "mlm2mlym", "sinh", "thai", "lao ", "tibt", "mym2mymr", "khmr", "latn"};
    static const u32 dflt[] = {OT_TAG('D', 'F', 'L', 'T'), OT_TAG('d', 'f', 'l', 't'), OT_TAG('l', 'a', 't', 'n')};
    const char *s = names[script];
    int n = 0;
    for (; *s; s += 4) v[n++] = OT_TAG(s[0], s[1], s[2], s[3]);
    for (int i = 0; i < K_COUNT(dflt) && n < 5; i++) v[n++] = dflt[i];
    v[n] = 0;
}

/* Language systems that change letters in books: the rest use the default one. */
static u32 lang_tag(const char *l) {
    static const struct { char code[3]; u32 tag; } known[] = {
        {"tr", OT_TAG('T', 'R', 'K', ' ')}, {"az", OT_TAG('A', 'Z', 'E', ' ')}, {"ro", OT_TAG('R', 'O', 'M', ' ')}, {"mo", OT_TAG('M', 'O', 'L', ' ')},
        {"sr", OT_TAG('S', 'R', 'B', ' ')}, {"mk", OT_TAG('M', 'K', 'D', ' ')}, {"bg", OT_TAG('B', 'G', 'R', ' ')}, {"ca", OT_TAG('C', 'A', 'T', ' ')},
        {"nl", OT_TAG('N', 'L', 'D', ' ')}, {"pl", OT_TAG('P', 'L', 'K', ' ')}, {"ur", OT_TAG('U', 'R', 'D', ' ')}, {"fa", OT_TAG('F', 'A', 'R', ' ')},
        {"sd", OT_TAG('S', 'N', 'D', ' ')}, {"mr", OT_TAG('M', 'A', 'R', ' ')}, {"ne", OT_TAG('N', 'E', 'P', ' ')}, {"sa", OT_TAG('S', 'A', 'N', ' ')},
        {"as", OT_TAG('A', 'S', 'M', ' ')}, {"ja", OT_TAG('J', 'A', 'N', ' ')}, {"ko", OT_TAG('K', 'O', 'R', ' ')}};
    for (int i = 0; l && i < K_COUNT(known); i++)
        if (!k_strnicmp(l, known[i].code, 2) && !(l[2] >= 'a' && l[2] <= 'z')) return known[i].tag;
    return 0;
}

static void add(OtPlan *p, const char *tags, int stage, u32 mask, const KFeature *v, int n) {
    for (; *tags; tags += 4) {
        u32 tag = OT_TAG(tags[0], tags[1], tags[2], tags[3]);
        int on = 1;
        for (int i = 0; i < n; i++)
            if (v[i].tag == tag) on = v[i].value;
        if (on) ot_add(p, tag, stage, mask, on);
    }
}

enum { LAST = 40 }; /* stage of the features that see the text in its final order */

KShaper *k_shaper_new(const KFont *f, KScript script, const char *lang, const KFeature *v, int n, int flags) {
    KShaper *s = k_alloc(sizeof(*s));
    u32 tags[6];
    tags_of(script, tags);
    s->font = f;
    s->script = script;
    s->flags = flags;
    ot_plan(&s->sub, f, 0, tags, lang_tag(lang));
    ot_plan(&s->pos, f, 1, tags, lang_tag(lang));
    s->pos.rtl = flags & K_SHAPE_RTL;
    add(&s->sub, "loclccmp", 0, M_ALL, v, n);
    if (script >= K_SCRIPT_ARABIC && script <= K_SCRIPT_NKO) {
        add(&s->sub, "isol", 1, M_ISOL, NULL, 0);
        add(&s->sub, "fina", 2, M_FINA, NULL, 0);
        add(&s->sub, "medi", 3, M_MEDI, NULL, 0);
        add(&s->sub, "init", 4, M_INIT, NULL, 0);
        add(&s->sub, "rlig", 5, M_ALL, v, n);
        add(&s->sub, "calt", 6, M_ALL, v, n);
    } else if (script >= K_SCRIPT_DEVANAGARI && script <= K_SCRIPT_SINHALA) {
        k_indic_plan(s);
    } else if (script == K_SCRIPT_KHMER) {
        add(&s->sub, "prefblwfabvfpstf", 1, M_ALL, NULL, 0);
        ot_add(&s->sub, OT_TAG('c', 'f', 'a', 'r'), 1, M_CFAR, 1);
    } else if (script == K_SCRIPT_MYANMAR) {
        add(&s->sub, "rphf", 1, M_ALL, NULL, 0);
        add(&s->sub, "pref", 2, M_ALL, NULL, 0);
        add(&s->sub, "blwf", 3, M_ALL, NULL, 0);
        add(&s->sub, "pstf", 4, M_ALL, NULL, 0);
    }
    if (script >= K_SCRIPT_DEVANAGARI) add(&s->sub, "presabvsblwspstshaln", LAST, M_ALL, v, n);
    add(&s->sub, "rligrclt", LAST, M_ALL, v, n);
    if (!(flags & K_SHAPE_NO_LIGA)) add(&s->sub, "caltcligliga", LAST, M_ALL, v, n);
    static const char known[] = "loclccmprligrcltcaltcligligakernisolfinamediinitpresabvsblwspstshalnmarkmkmk";
    for (int i = 0; i < n; i++) { /* those the text asks for */
        int own = 0;
        for (const char *k = known; *k && !own; k += 4) own = v[i].tag == OT_TAG(k[0], k[1], k[2], k[3]);
        if (v[i].value > 0 && (!own || flags & K_SHAPE_NO_LIGA)) ot_add(&s->sub, v[i].tag, LAST, M_ALL, v[i].value);
        if (v[i].value > 0 && !own) ot_add(&s->pos, v[i].tag, 0, M_ALL, v[i].value);
    }
    if (!(flags & K_SHAPE_NO_KERN)) add(&s->pos, "kern", 0, M_ALL, v, n);
    add(&s->pos, "cursdistabvmblwmmarkmkmk", 0, M_ALL, NULL, 0);
    s->idle = !s->sub.n && !s->pos.n;
    return s;
}

void k_shaper_free(KShaper *s) {
    if (!s) return;
    ot_plan_free(&s->sub);
    ot_plan_free(&s->pos);
    k_free(s);
}

int k_font_has_feature(const KFont *f, KScript script, u32 tag) {
    OtPlan p;
    u32 tags[6];
    tags_of(script, tags);
    ot_plan(&p, f, 0, tags, 0);
    ot_add(&p, tag, 0, M_ALL, 1);
    int n = p.n;
    ot_plan_free(&p);
    return n > 0;
}

/* ---- joining ------------------------------------------------------------------------ */

static int is_mark(u32 cp) {
    static const u16 v[][2] = {
        {0x300, 0x36F}, {0x483, 0x489}, {0x591, 0x5BD}, {0x5BF, 0x5BF}, {0x5C1, 0x5C2}, {0x5C4, 0x5C5}, {0x5C7, 0x5C7}, {0x610, 0x61A},
        {0x64B, 0x65F}, {0x670, 0x670}, {0x6D6, 0x6DC}, {0x6DF, 0x6E4}, {0x6E7, 0x6E8}, {0x6EA, 0x6ED}, {0x711, 0x711}, {0x730, 0x74A},
        {0x7EB, 0x7F3}, {0x8D3, 0x8FF}, {0xE31, 0xE31}, {0xE34, 0xE3A}, {0xE47, 0xE4E}, {0xEB1, 0xEB1}, {0xEB4, 0xEBC}, {0xEC8, 0xECD},
        {0xF71, 0xF7E}, {0xF80, 0xF84}, {0xF8D, 0xFBC}, {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x20D0, 0x20FF}, {0x3099, 0x309A}, {0xFE20, 0xFE2F}};
    for (int i = 0; i < K_COUNT(v) && cp >= v[i][0]; i++)
        if (cp <= v[i][1]) return 1;
    return 0;
}

enum { J_NONE, J_RIGHT, J_DUAL, J_CAUSE, J_SKIP }; /* right: only to the letter before */

static int joining(u32 cp) {
    static const u16 right[][2] = {
        {0x622, 0x625}, {0x627, 0x627}, {0x629, 0x629}, {0x62F, 0x632}, {0x648, 0x648}, {0x671, 0x673}, {0x675, 0x677}, {0x688, 0x699},
        {0x6C0, 0x6C0}, {0x6C3, 0x6CB}, {0x6CD, 0x6CD}, {0x6CF, 0x6CF}, {0x6D2, 0x6D3}, {0x6D5, 0x6D5}, {0x6EE, 0x6EF}, {0x710, 0x710},
        {0x715, 0x719}, {0x71E, 0x71E}, {0x728, 0x728}, {0x72A, 0x72A}, {0x72C, 0x72C}, {0x72F, 0x72F}, {0x74D, 0x74D}, {0x759, 0x75B},
        {0x76B, 0x76C}, {0x771, 0x771}, {0x773, 0x774}, {0x778, 0x779}, {0x8AA, 0x8AC}, {0x8AE, 0x8AE}, {0x8B1, 0x8B2}, {0x8B9, 0x8B9}};
    static const u16 dual[][2] = {
        {0x620, 0x620}, {0x626, 0x626}, {0x628, 0x628}, {0x62A, 0x62E}, {0x633, 0x63F}, {0x641, 0x64A}, {0x66E, 0x66F}, {0x678, 0x687},
        {0x69A, 0x6BF}, {0x6C1, 0x6C2}, {0x6CC, 0x6CC}, {0x6CE, 0x6CE}, {0x6D0, 0x6D1}, {0x6FA, 0x6FC}, {0x6FF, 0x6FF}, {0x712, 0x72F},
        {0x74E, 0x77F}, {0x7CA, 0x7EA}, {0x8A0, 0x8A9}, {0x8AF, 0x8C7}};
    if (cp == 0x640 || cp == 0x7FA || cp == 0x200D) return J_CAUSE;
    if (cp < 0x620 || cp > 0x8FF) return J_NONE;
    if (is_mark(cp)) return J_SKIP;
    for (int i = 0; i < K_COUNT(right) && cp >= right[i][0]; i++)
        if (cp <= right[i][1]) return J_RIGHT;
    for (int i = 0; i < K_COUNT(dual) && cp >= dual[i][0]; i++)
        if (cp <= dual[i][1]) return J_DUAL;
    return J_NONE;
}

static void join(KGlyphs *g, u32 before, u32 after) {
    int last = -1, prev = joining(before);
    for (int i = 0; i <= g->n; i++) {
        int j = joining(i < g->n ? g->v[i].cp : after);
        if (j == J_SKIP) continue;
        int link = (prev == J_DUAL || prev == J_CAUSE) && j != J_NONE;
        if (link && last >= 0) g->v[last].mask = g->v[last].mask & M_FINA ? M_ALL | M_MEDI : M_ALL | M_INIT;
        if (i < g->n && j != J_NONE && j != J_CAUSE) g->v[i].mask = M_ALL | (link ? M_FINA : M_ISOL);
        last = j == J_NONE || j == J_CAUSE ? -1 : i;
        prev = j;
    }
}

/* Fonts without joining features may still have the forms as characters. First
 * form of each letter, in the order isolated, final, initial, medial. */
static void presentation(const KShaper *s, KGlyphs *g) {
    static const u16 forms[][2] = {
        {0x621, 0xFE80}, {0x622, 0xFE81}, {0x623, 0xFE83}, {0x624, 0xFE85}, {0x625, 0xFE87}, {0x626, 0xFE89}, {0x627, 0xFE8D},
        {0x628, 0xFE8F}, {0x629, 0xFE93}, {0x62A, 0xFE95}, {0x62B, 0xFE99}, {0x62C, 0xFE9D}, {0x62D, 0xFEA1}, {0x62E, 0xFEA5},
        {0x62F, 0xFEA9}, {0x630, 0xFEAB}, {0x631, 0xFEAD}, {0x632, 0xFEAF}, {0x633, 0xFEB1}, {0x634, 0xFEB5}, {0x635, 0xFEB9},
        {0x636, 0xFEBD}, {0x637, 0xFEC1}, {0x638, 0xFEC5}, {0x639, 0xFEC9}, {0x63A, 0xFECD}, {0x641, 0xFED1}, {0x642, 0xFED5},
        {0x643, 0xFED9}, {0x644, 0xFEDD}, {0x645, 0xFEE1}, {0x646, 0xFEE5}, {0x647, 0xFEE9}, {0x648, 0xFEED}, {0x649, 0xFEEF},
        {0x64A, 0xFEF1}, {0x67E, 0xFB56}, {0x686, 0xFB7A}, {0x698, 0xFB8A}, {0x6A9, 0xFB8E}, {0x6AF, 0xFB92}, {0x6CC, 0xFBFC}};
    static const u16 alef[][2] = {{0x622, 0xFEF5}, {0x623, 0xFEF7}, {0x625, 0xFEF9}, {0x627, 0xFEFB}};
    int out = 0;
    for (int i = 0; i < g->n; i++) {
        KGlyph a = g->v[i];
        u32 f = 0;
        int shape = a.mask & M_FINA ? 1 : a.mask & M_INIT ? 2 : a.mask & M_MEDI ? 3 : 0;
        for (int k = 0; a.cp == 0x644 && i + 1 < g->n && k < 4; k++)
            if (alef[k][0] == g->v[i + 1].cp) f = alef[k][1] + (u32)(shape & 1);
        int lam = f && k_font_glyph(s->font, f);
        if (!lam) f = 0;
        for (int k = 0; !f && k < K_COUNT(forms); k++)
            if (forms[k][0] == a.cp) f = forms[k][1] + (u32)shape;
        int id = f ? k_font_glyph(s->font, f) : 0;
        if (id) a.glyph = id;
        g->v[out++] = a;
        i += lam;
    }
    g->n = out;
}

/* ---- the run --------------------------------------------------------------------------- */

/* Marks of a letter in the order fonts expect: what changes the letter first. */
static int mark_rank(u32 cp) {
    static const u8 hebrew[] = {22, 15, 16, 17, 23, 18, 19, 20, 21, 14, 14, 24, 12, 25, 0, 13, 0, 10, 11}; /* from U+05B0 */
    if (cp >= 0x5B0 && cp <= 0x5C2) return hebrew[cp - 0x5B0];
    if (cp >= 0x64B && cp <= 0x652) return cp == 0x651 ? 27 : 28 + (int)(cp - 0x64B);
    return 0;
}

static void order_marks(KGlyphs *g) {
    for (int i = 1; i < g->n; i++) {
        int rank = mark_rank(g->v[i].cp);
        for (int k = i; rank && k && mark_rank(g->v[k - 1].cp) > rank; k--) {
            KGlyph one = g->v[k];
            int a = g->v[k - 1].cluster, b = one.cluster;
            g->v[k] = g->v[k - 1];
            g->v[k - 1] = one;
            g->v[k - 1].cluster = a;
            g->v[k].cluster = b;
        }
    }
}

/* Sara am is a mark and a letter: the mark goes under the tone before it. */
static void sara_am(const KFont *f, KGlyphs *g) {
    for (int i = 0; i < g->n; i++) {
        u32 cp = g->v[i].cp, lao = cp == 0xEB3 ? 0x80 : 0;
        if (cp != 0xE33 && cp != 0xEB3) continue;
        int ring = k_font_glyph(f, 0xE4D + lao), aa = k_font_glyph(f, 0xE32 + lao), k = i;
        if (!ring || !aa) continue;
        KGlyph one = g->v[i];
        K_PUSH(g->v, g->n, g->cap, one);
        while (k > 0 && g->v[k - 1].cp - lao >= 0xE47 && g->v[k - 1].cp - lao <= 0xE4E) k--;
        memmove(g->v + k + 1, g->v + k, (size_t)(g->n - k - 1) * sizeof(one));
        g->v[k].cp = 0xE4D + lao;
        g->v[k].glyph = ring;
        for (int j = k; j <= i + 1; j++) g->v[j].cluster = g->v[k].cluster < g->v[k + 1].cluster ? g->v[k].cluster : g->v[k + 1].cluster;
        g->v[i + 1] = one;
        g->v[i + 1].cp = 0xE32 + lao;
        g->v[i + 1].glyph = aa;
        g->v[i + 1].cluster = g->v[i].cluster;
        i++;
    }
}

static float climb(KGlyphs *g, int i, int depth) {
    KGlyph *a = &g->v[i];
    int to = a->chain;
    if (!to || depth > 200 || i + to < 0 || i + to >= g->n) return a->rise;
    a->chain = 0;
    return a->rise += climb(g, i + to, depth + 1);
}

void k_shape(const KShaper *s, KGlyphs *g, u32 before, u32 after) {
    int indic = s->script >= K_SCRIPT_DEVANAGARI && s->script <= K_SCRIPT_SINHALA;
    for (int i = 0; i < g->n; i++) {
        KGlyph *a = &g->v[i];
        a->mask = M_ALL;
        a->cls = is_mark(a->cp) ? OT_MARK : OT_BASE;
        int c = ot_class(s->sub.s, a->glyph);
        if (c) a->cls = (u8)c;
    }
    if (s->script >= K_SCRIPT_ARABIC && s->script <= K_SCRIPT_NKO) {
        join(g, before, after);
        if (!ot_would(&s->sub, M_FINA | M_INIT, (int[]){k_font_glyph(s->font, 0x628)}, 1) && s->script == K_SCRIPT_ARABIC) presentation(s, g);
    }
    if (s->script == K_SCRIPT_HEBREW || s->script == K_SCRIPT_ARABIC) order_marks(g);
    if (s->script == K_SCRIPT_THAI || s->script == K_SCRIPT_LAO) sara_am(s->font, g);
    if (s->script == K_SCRIPT_KHMER || s->script == K_SCRIPT_MYANMAR) k_khmer_order(s->font, g, s->script == K_SCRIPT_MYANMAR);
    if (indic) {
        k_indic_shape(s, g);
        ot_apply(&s->sub, LAST, g);
    } else {
        ot_apply(&s->sub, -1, g);
    }
    for (int i = 0; i < g->n; i++) {
        KGlyph *a = &g->v[i];
        a->adv = a->glyph ? k_font_advance(s->font, a->glyph) : 0;
        a->x = a->y = a->rise = 0;
        a->back = a->chain = 0;
        if (a->cls == OT_MARK && !indic && s->script != K_SCRIPT_KHMER && s->script != K_SCRIPT_MYANMAR) a->adv = 0;
    }
    ot_apply(&s->pos, -1, g);
    for (int i = 0; i < g->n; i++) {
        KGlyph *a = &g->v[i];
        a->y += climb(g, i, 0);
        if (a->back) a->adv = 0;
    }
    /* old fonts kern with their own table */
    if (!(s->flags & K_SHAPE_NO_KERN) && !s->pos.n)
        for (int i = 0; i + 1 < g->n; i++) g->v[i].adv += k_font_kern(s->font, g->v[i].glyph, g->v[i + 1].glyph);
    /* what hangs from a glyph that itself was moved goes along */
    for (int i = 0; i < g->n; i++) {
        KGlyph *a = &g->v[i];
        if (!a->back) continue;
        const KGlyph *b = &g->v[i - a->back];
        a->x += b->x;
        a->y += b->y;
        a->back += b->back;
    }
}