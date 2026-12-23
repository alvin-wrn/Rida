/* Which font draws which character: @font-face, installed families, fallback. */
#include "web/layout/box.h"

/* The faces for one combination of family list, weight, slant and language. */
typedef struct FontList {
    struct FontList *next;
    const void *families;
    int nfamilies, weight, italic, lang;
    int n;
    int face[24];
    struct { u32 cp; int face; } cache[256]; /* direct mapped, cp + 1 */
} FontList;

enum { LANG_NONE, LANG_JA, LANG_ZH_HANS, LANG_ZH_HANT, LANG_KO };

static int lang_id(const char *l) {
    if (!l) return LANG_NONE;
    if (!k_strnicmp(l, "ja", 2)) return LANG_JA;
    if (!k_strnicmp(l, "ko", 2)) return LANG_KO;
    if (k_strnicmp(l, "zh", 2)) return LANG_NONE;
    for (const char *s = l; *s; s++)
        if (!k_strnicmp(s, "hant", 4) || !k_strnicmp(s, "tw", 2) || !k_strnicmp(s, "hk", 2)) return LANG_ZH_HANT;
    return LANG_ZH_HANS;
}

static int add_face(WebDoc *d, KFont *f, int bold, int oblique, const CssFontFace *rule) {
    for (int i = 0; i < d->nfaces; i++) {
        const Face *o = d->faces[i];
        if (o->font == f && o->bold == bold && o->oblique == oblique && o->ranges == (rule ? rule->ranges : NULL)) return i;
    }
    if (d->nfaces >= 0xFFFF) return 0;
    Face *n = k_arena_alloc(&d->arena, sizeof(*n));
    n->font = f;
    n->bold = (u8)bold;
    n->oblique = (u8)oblique;
    n->embedded = rule != NULL;
    if (rule) {
        n->ranges = rule->ranges;
        n->nranges = rule->nranges;
    }
    K_PUSH(d->faces, d->nfaces, d->cfaces, n);
    return d->nfaces - 1;
}

/* Distance between the weight asked for and what a face offers (CSS Fonts 4, 5.2). */
static int weight_cost(int want, int lo, int hi) {
    if (want >= lo && want <= hi) return 0;
    int have = want < lo ? lo : hi, d = have > want ? have - want : want - have;
    if (want >= 400 && want <= 500) return have > want && have <= 500 ? d : have < want ? 1000 + d : 2000 + d;
    if (want < 400) return have < want ? d : 1000 + d;
    return have > want ? d : 1000 + d;
}

static KFont *load(WebDoc *d, const CssFontFace *f) {
    for (int i = 0; i < f->nsrc; i++) {
        KFont *k = f->src[i].local ? k_sysfont(f->src[i].name, f->weight_lo, f->italic) : web_env_font(d->env, f->src[i].name);
        if (k) return k;
    }
    return NULL;
}

static void put(FontList *l, int face) {
    for (int i = 0; i < l->n; i++)
        if (l->face[i] == face) return;
    if (l->n < K_COUNT(l->face)) l->face[l->n++] = face;
}

static int add_embedded(WebDoc *d, FontList *l, const char *family) {
    int best = 1 << 30, found = 0;
    for (int i = 0; i < d->nfont_rules; i++) {
        const CssFontFace *f = d->font_rules[i];
        if (k_stricmp(f->family, family)) continue;
        int c = weight_cost(l->weight, f->weight_lo, f->weight_hi) + (f->italic != l->italic) * 10000;
        best = K_MIN(best, c);
    }
    /* several faces may share the style and split the characters among them */
    for (int i = d->nfont_rules; best < 1 << 30 && i-- > 0;) {
        const CssFontFace *f = d->font_rules[i];
        if (k_stricmp(f->family, family) ||
            weight_cost(l->weight, f->weight_lo, f->weight_hi) + (f->italic != l->italic) * 10000 != best)
            continue;
        KFont *k = load(d, f);
        if (!k) continue;
        put(l, add_face(d, k, l->weight >= 600 && f->weight_hi < 600, l->italic && !f->italic, f));
        found = 1;
    }
    return found;
}

static int add_installed(WebDoc *d, FontList *l, const char *family) {
    KFont *k = k_sysfont(family, l->weight, l->italic);
    if (!k) return 0;
    const KFontMetrics *m = k_font_metrics(k);
    put(l, add_face(d, k, l->weight >= 600 && m->weight < 600, l->italic && !m->italic, NULL));
    return 1;
}

static int is_generic(const char *f, int *sans) {
    static const char *const serif[] = {"serif", "ui-serif", "Georgia", "Times", "Times New Roman"};
    static const char *const other[] = {"sans-serif", "ui-sans-serif", "system-ui", "monospace", "Arial", "Helvetica", "Verdana"};
    for (int i = 0; i < K_COUNT(serif); i++)
        if (!k_stricmp(serif[i], f)) return *sans = 0, 1;
    for (int i = 0; i < K_COUNT(other); i++)
        if (!k_stricmp(other[i], f)) return *sans = 1, 1;
    return 0;
}

/* A family for East Asian text that goes with the generic one asked for. */
static void add_cjk(WebDoc *d, FontList *l, int sans) {
    static const char *const fams[5][2][3] = {
        {{"Yu Mincho", "MS Mincho", "Yu Gothic"}, {"Yu Gothic", "Meiryo", "MS Gothic"}},
        {{"Yu Mincho", "MS Mincho", "Yu Gothic"}, {"Yu Gothic", "Meiryo", "MS Gothic"}},
        {{"SimSun", "NSimSun", "Microsoft YaHei"}, {"Microsoft YaHei", "SimHei", "SimSun"}},
        {{"PMingLiU", "MingLiU", "Microsoft JhengHei"}, {"Microsoft JhengHei", "PMingLiU", "SimSun"}},
        {{"Batang", "Malgun Gothic", "Gulim"}, {"Malgun Gothic", "Gulim", "Batang"}}};
    for (int i = 0; i < 3; i++)
        if (add_installed(d, l, fams[l->lang][sans][i])) return;
}

static FontList *list_for(WebDoc *d, const Style *s, const char *lang) {
    int id = lang_id(lang);
    for (FontList *l = d->font_lists; l; l = l->next)
        if (l->families == s->font_family.v && l->weight == s->font_weight && l->italic == s->font_italic && l->lang == id) return l;
    FontList *l = k_arena_alloc(&d->arena, sizeof(*l));
    l->families = s->font_family.v;
    l->weight = s->font_weight;
    l->italic = s->font_italic;
    l->lang = id;
    int sans = 0, generic = 0;
    for (int i = 0; i < s->font_family.n; i++) {
        const char *f = ((const char *const *)s->font_family.v)[i];
        if (!add_embedded(d, l, f)) add_installed(d, l, f);
        generic |= is_generic(f, &sans);
    }
    if (!generic) add_installed(d, l, "serif");
    if (!l->n) add_installed(d, l, "Segoe UI");
    if (!l->n) { /* no fonts at all: something must answer */
        KFont *any = k_sysfont_for_char('A', 400, 0);
        if (any) put(l, add_face(d, any, 0, 0, NULL));
    }
    add_cjk(d, l, sans);
    l->next = d->font_lists;
    return d->font_lists = l;
}

static int covers(const Face *f, u32 cp) {
    if (f->nranges) {
        int in = 0;
        for (int i = 0; i < f->nranges && !in; i++) in = cp >= f->ranges[i].lo && cp <= f->ranges[i].hi;
        if (!in) return 0;
    }
    return k_font_glyph(f->font, cp) != 0;
}

int web_face_for(WebDoc *d, const Style *s, const char *lang, u32 cp, int prefer) {
    FontList *l = list_for(d, s, lang);
    int slot = (int)(cp % K_COUNT(l->cache));
    if (l->cache[slot].cp == cp + 1) return l->cache[slot].face;
    int face = -1;
    for (int i = 0; i < l->n && face < 0; i++)
        if (covers(d->faces[l->face[i]], cp)) face = l->face[i];
    if (face < 0 && cp >= 0x80) {
        KFont *k = k_sysfont_for_char(cp, l->weight, l->italic);
        if (k) {
            const KFontMetrics *m = k_font_metrics(k);
            face = add_face(d, k, l->weight >= 600 && m->weight < 600, l->italic && !m->italic, NULL);
        }
    }
    if (face < 0) return prefer >= 0 ? prefer : l->n ? l->face[0] : 0;
    l->cache[slot].cp = cp + 1;
    l->cache[slot].face = face;
    return face;
}

int web_face_find(const WebDoc *d, const Style *s, u32 cp) {
    for (const FontList *l = d->font_lists; l; l = l->next) {
        if (l->families != s->font_family.v || l->weight != s->font_weight || l->italic != s->font_italic) continue;
        for (int i = 0; i < l->n; i++)
            if (covers(d->faces[l->face[i]], cp)) return l->face[i];
        break;
    }
    for (int i = 0; i < d->nfaces; i++)
        if (covers(d->faces[i], cp)) return i;
    return -1;
}

int web_face_primary(WebDoc *d, const Style *s) {
    FontList *l = list_for(d, s, NULL);
    for (int i = 0; i < l->n; i++) /* the first one that can set a space, as the specification says */
        if (covers(d->faces[l->face[i]], ' ')) return l->face[i];
    return l->n ? l->face[0] : 0;
}

void web_font_extent(WebDoc *d, const Style *s, float *ascent, float *descent, float *gap) {
    *ascent = 0.9f * s->font_size;
    *descent = 0.25f * s->font_size;
    *gap = 0;
    int f = web_face_primary(d, s);
    if (f >= d->nfaces) return;
    const KFontMetrics *m = k_font_metrics(d->faces[f]->font);
    /* broken metrics would send lines off the page */
    float a = K_CLAMP(m->ascent, 0.2f, 3.0f), b = K_CLAMP(m->descent, 0.0f, 2.0f);
    *ascent = a * s->font_size;
    *descent = b * s->font_size;
    *gap = K_CLAMP(m->line_gap, 0.0f, 1.0f) * s->font_size;
}

float web_line_height(WebDoc *d, const Style *s) {
    float a, b, g, h;
    if (s->line_height.kind == L_FR) h = s->line_height.v * s->font_size;
    else if (s->line_height.kind == L_LEN) h = s->line_height.v;
    else {
        web_font_extent(d, s, &a, &b, &g);
        h = (a + b + g) * s->line_factor;
    }
    return K_CLAMP(K_MAX(h, s->line_min), 0, 1e5f);
}
