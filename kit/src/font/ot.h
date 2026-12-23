/* OpenType layout: lookups of GSUB and GPOS applied to a run of glyphs. */
#ifndef KIT_OT_H
#define KIT_OT_H

#include "sfnt.h"

enum { OT_BASE = 1, OT_LIG = 2, OT_MARK = 3 }; /* KGlyph.cls */

typedef struct OtLookup {
    int index, stage, value;
    u32 mask;          /* glyphs it reaches: any of these bits */
} OtLookup;

typedef struct OtPlan {
    const KSfnt *s;
    int gpos, rtl, fresh; /* fresh: the font follows the newer rules for its script */
    OtLookup *v;       /* by stage, then in the order of the font */
    int n, cap;
    size_t sys;        /* language system in the table */
} OtPlan;

/* `scripts`: tags in order of preference, 0 ends. */
void ot_plan(OtPlan *p, const KFont *f, int gpos, const u32 *scripts, u32 lang);
void ot_add(OtPlan *p, u32 tag, int stage, u32 mask, int value);
void ot_plan_free(OtPlan *p);
void ot_apply(const OtPlan *p, int stage, KGlyphs *g); /* -1: every stage */
/* Whether what was added with this mask does something to these glyphs. */
int ot_would(const OtPlan *p, u32 mask, const int *g, int n);
int ot_class(const KSfnt *s, int glyph);               /* 0 = the font does not say */

#define OT_TAG(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))

/* indic.c: puts the letters of each syllable in the order they are drawn. */
struct KShaper;
void k_indic_shape(const struct KShaper *s, KGlyphs *g);
void k_indic_plan(struct KShaper *s);
void k_khmer_order(const KFont *f, KGlyphs *g, int myanmar);

struct KShaper {
    const KFont *font;
    int script, flags, idle;
    OtPlan sub, pos;
};

enum { /* masks: 1 reaches every glyph */
    M_ALL = 1, M_ISOL = 2, M_FINA = 4, M_INIT = 8, M_MEDI = 16,
    M_RPHF = 32, M_PREF = 64, M_BLWF = 128, M_ABVF = 256, M_HALF = 512, M_PSTF = 1024, M_CFAR = 2048, M_WORD = 4096,
    M_NUKT = 8192 /* to ask, not to restrict */
};

#endif