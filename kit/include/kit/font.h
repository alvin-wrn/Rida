/* Outline fonts. All metrics are in em units (1.0 = the font size), y up. */
#ifndef KIT_FONT_H
#define KIT_FONT_H

#include "kit/draw.h"

typedef struct KFont KFont;

/* sfnt (TrueType, OpenType/CFF, TTC), WOFF 1, bare CFF or Type 1. The data is
 * copied unless `borrow` is set, in which case it must outlive the font.
 * Fonts are immutable once open and can be used from any thread. */
KFont *k_font_open(const u8 *data, size_t n, int index, int borrow);
void k_font_free(KFont *f);

int k_font_glyph_count(const KFont *f);
int k_font_glyph(const KFont *f, u32 cp);                     /* 0 = missing */
int k_font_glyph_by_name(const KFont *f, const char *name);   /* CFF, Type 1, post; 0 */
int k_font_glyph_by_cid(const KFont *f, int cid);             /* CID-keyed CFF; else cid */
/* A specific cmap subtable, for PDF simple fonts. -1 when it does not exist. */
int k_font_glyph_cmap(const KFont *f, int platform, int encoding, u32 code);
/* The encoding built into a CFF / Type 1 font. */
int k_font_glyph_builtin(const KFont *f, int code);
/* Name of a glyph in a CFF or Type 1 font. Returns 0 when it has none. */
int k_font_glyph_name(const KFont *f, int glyph, char *buf, int size);
int k_font_is_cid(const KFont *f);

float k_font_advance(const KFont *f, int glyph);
float k_font_kern(const KFont *f, int left, int right);
/* Standard ligature starting at g[0]: its glyph and how many it replaces, or 0. */
int k_font_ligature(const KFont *f, const int *g, int n, int *used);
int k_font_vertical(const KFont *f, int glyph); /* form for vertical text, or the same */

/* ---- complex text (src/font/shape.c): GSUB, GPOS and the order of the letters ---- */

typedef enum {
    K_SCRIPT_COMMON, K_SCRIPT_LATIN, K_SCRIPT_GREEK, K_SCRIPT_CYRILLIC, K_SCRIPT_CJK, K_SCRIPT_HEBREW,
    K_SCRIPT_ARABIC, K_SCRIPT_SYRIAC, K_SCRIPT_NKO,
    K_SCRIPT_DEVANAGARI, K_SCRIPT_BENGALI, K_SCRIPT_GURMUKHI, K_SCRIPT_GUJARATI, K_SCRIPT_ORIYA, K_SCRIPT_TAMIL,
    K_SCRIPT_TELUGU, K_SCRIPT_KANNADA, K_SCRIPT_MALAYALAM, K_SCRIPT_SINHALA,
    K_SCRIPT_THAI, K_SCRIPT_LAO, K_SCRIPT_TIBETAN, K_SCRIPT_MYANMAR, K_SCRIPT_KHMER, K_SCRIPT_OTHER
} KScript;
KScript k_script_of(u32 cp); /* COMMON: takes that of the text around it */

typedef struct KGlyph {
    u32 cp;            /* in: character, */
    int glyph;         /* and its glyph; out: what to draw */
    int cluster;       /* in: any growing number; out: the first of those it stands for */
    float adv;         /* in: advance of the glyph; out: with kerning */
    float x, y;        /* out: from the pen or, with `back`, from the origin of the glyph so many before */
    int back;
    /* the rest is for the shaper */
    u32 mask;
    int chain, syllable;
    float rise;
    u8 cls, lig, part, cat, pos, changed, ligated;
} KGlyph;
typedef struct KGlyphs { KGlyph *v; int n, cap; } KGlyphs;
typedef struct KFeature { u32 tag; int value; } KFeature; /* 0 turns one off */

/* A font made ready for one script. Read-only once made. */
typedef struct KShaper KShaper;
enum { K_SHAPE_RTL = 1, K_SHAPE_NO_LIGA = 2, K_SHAPE_NO_KERN = 4 };
KShaper *k_shaper_new(const KFont *f, KScript script, const char *lang, const KFeature *v, int n, int flags);
void k_shaper_free(KShaper *s);
/* A run of one font and script, in the order it is read. `before`, `after`: the
 * characters around it, for scripts whose letters join. */
void k_shape(const KShaper *s, KGlyphs *g, u32 before, u32 after);
int k_font_has_feature(const KFont *f, KScript script, u32 tag);

/* Appends the outline. Returns 0 if the glyph is empty or damaged. */
int k_font_outline(const KFont *f, int glyph, KPath *out);

typedef struct KFontMetrics {
    float ascent, descent, line_gap; /* descent is positive, below the baseline */
    float x_height, cap_height;
    float underline_pos, underline_size;
    int weight, italic;
} KFontMetrics;
const KFontMetrics *k_font_metrics(const KFont *f);

/* Draws a glyph. `m` maps em space (y up) to device space. Small upright text
 * goes through a process-wide cache of rendered glyphs. */
void k_canvas_glyph(KCanvas *c, const KFont *f, int glyph, KMat m, const KPaint *paint);

/* ---- installed fonts (src/font/system.c). Never freed. ---- */

/* Adds the .ttf and .otf files of a folder to the installed ones. Calling it
 * again picks up new files. Any thread. */
void k_sysfont_add_folder(const wchar_t *dir);
/* Calls fn once for each family, in no particular order. */
void k_sysfont_families(void (*fn)(void *user, const char *family, int added), void *user);
/* Family written inside a font file; 0 if it is not a font. */
int k_font_family_name(const u8 *data, size_t n, char *out, int size);
/* Nearest style of an installed family, or NULL if the family is missing.
 * Understands serif, sans-serif, monospace, cursive, fantasy, system-ui. */
KFont *k_sysfont(const char *family, int weight, int italic);
/* An installed font that has a glyph for `cp`, or NULL. */
KFont *k_sysfont_for_char(u32 cp, int weight, int italic);

/* ---- internal, shared by the font readers in src/font/ ---- */

typedef struct KFontOps {
    int (*outline)(const KFont *f, int glyph, KPath *out);
    int (*by_name)(const KFont *f, const char *name);
    int (*by_cid)(const KFont *f, int cid);
    int (*builtin)(const KFont *f, int code);
    float (*advance)(const KFont *f, int glyph);
    void (*free)(KFont *f);
    int (*name)(const KFont *f, int glyph, char *buf, int size);
} KFontOps;

struct KFont {
    const u8 *data;
    size_t size;
    u8 *owned;
    int glyphs, is_cid;
    u32 id; /* unique, keys the glyph cache */
    KFontMetrics metrics;
    KFontOps ops;
    void *impl;       /* reader state for outlines (glyf / CFF / Type 1) */
    struct KSfnt *sfnt; /* tables, or NULL for bare fonts */
};
KFont *k_cff_open(KFont *f, const u8 *data, size_t n);  /* fills impl and ops; NULL = bad */
KFont *k_type1_open(KFont *f, const u8 *data, size_t n);
const char *k_cff_standard_string(int sid);             /* sid < 391 */
extern const u16 k_cff_standard_encoding[256];          /* code -> sid */

#endif
