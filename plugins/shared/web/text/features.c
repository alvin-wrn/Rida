/* From the font properties of a style to the OpenType features of a font. */
#include "web/text/text.h"

struct Shaping {
    struct Shaping *next;
    const void *features;
    int nfeatures, face;
    u8 script, caps, numeric, position, liga, kern, rtl;
    u16 east_asian;
    char lang[4];
    KShaper *shaper;
};

void web_free_shapers(WebDoc *d) {
    for (Shaping *s = d->shapers, *next; s; s = next) {
        next = s->next;
        k_shaper_free(s->shaper);
        k_free(s);
    }
    d->shapers = NULL;
}

static u32 tag_of(const char *s) { return (u32)(u8)s[0] << 24 | (u32)(u8)s[1] << 16 | (u32)(u8)s[2] << 8 | (u8)s[3]; }

/* Tags of the bits that are set, in the order of the keywords in props.c. */
static int bits(KFeature *v, int n, unsigned set, const char *tags) {
    for (; *tags; tags += 4, set >>= 1) {
        KFeature f = {tag_of(tags), 1};
        if (set & 1) v[n++] = f;
    }
    return n;
}

const KShaper *web_shaper(WebDoc *d, const Style *s, int face, KScript script, const char *lang, int rtl) {
    Shaping k;
    memset(&k, 0, sizeof(k));
    k.features = s->font_features.v;
    k.nfeatures = s->font_features.n;
    k.face = face;
    k.script = (u8)script;
    k.caps = s->font_caps;
    k.numeric = s->var_numeric;
    k.position = s->var_position;
    k.liga = (u8)(s->no_liga | (css_px(s->letter_spacing, 0) != 0));
    k.kern = s->font_kerning;
    k.rtl = (u8)rtl;
    k.east_asian = s->var_east_asian;
    if (lang) k_strlcpy(k.lang, lang, sizeof(k.lang));
    for (Shaping *q = d->shapers; q; q = q->next)
        if (q->features == k.features && q->nfeatures == k.nfeatures && q->face == face && q->script == k.script && q->caps == k.caps &&
            q->numeric == k.numeric && q->position == k.position && q->liga == k.liga && q->kern == k.kern && q->rtl == k.rtl &&
            q->east_asian == k.east_asian && !strcmp(q->lang, k.lang))
            return q->shaper;

    static const char *const caps[] = {"", "smcp", "smcpc2sc", "pcap", "pcapc2pc", "unic", "titl"};
    KFeature v[64];
    int n = bits(v, 0, 3, caps[s->font_caps]);
    n = bits(v, n, s->var_numeric, "lnumonumpnumtnumfracafrcordnzero");
    n = bits(v, n, s->var_position, "subssups");
    n = bits(v, n, s->var_east_asian, "jp78jp83jp90jp04smpltradfwidpwidruby");
    n = bits(v, n, s->no_liga >> 1, "dlighlighist");
    if (s->no_liga & 16) {
        KFeature off = {tag_of("calt"), 0};
        v[n++] = off;
    }
    const CssFeature *own = s->font_features.v;
    for (int i = 0; i < s->font_features.n && n < K_COUNT(v); i++, n++) v[n].tag = own[i].tag, v[n].value = own[i].value;
    Shaping *made = k_alloc(sizeof(*made));
    *made = k;
    made->shaper = k_shaper_new(d->faces[face]->font, script, lang, v, n,
                                (rtl ? K_SHAPE_RTL : 0) | (k.liga & 1 ? K_SHAPE_NO_LIGA : 0) | (k.kern ? K_SHAPE_NO_KERN : 0));
    made->next = d->shapers;
    d->shapers = made;
    return made->shaper;
}

int web_face_has(WebDoc *d, int face, u32 tag) {
    Face *f = d->faces[face];
    if (f->asked != tag) {
        f->asked = tag;
        f->answer = (u8)k_font_has_feature(f->font, K_SCRIPT_LATIN, tag);
    }
    return f->answer;
}

int web_face_contextual(WebDoc *d, int face) {
    Face *f = d->faces[face];
    if (!f->contextual)
        f->contextual = k_font_has_feature(f->font, K_SCRIPT_LATIN, tag_of("calt")) || k_font_has_feature(f->font, K_SCRIPT_LATIN, tag_of("clig")) ? 2 : 1;
    return f->contextual == 2;
}