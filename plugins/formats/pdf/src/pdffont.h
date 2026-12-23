/* PDF font dictionaries on top of the kit's font readers. */
#ifndef PDF_FONT_H
#define PDF_FONT_H

#include "cmap.h"
#include "doc.h"
#include "kit/font.h"

typedef struct Font Font;

/* One character of a shown string. Sizes are in text space (1 = font size). */
typedef struct FontChar {
    u32 code;
    int bytes;
    int cid;
    const KFont *font; /* NULL when there is nothing to draw */
    int glyph;
    float stretch;     /* horizontal scale that makes a substitute fit */
    float width;
    float vx, vy, down; /* vertical writing: origin offset and advance */
} FontChar;

/* Cached for the document. NULL if the dictionary is not a font. */
const Font *font_get(Doc *d, const Obj *dict, CacheItem **item);
/* Reads the next character; returns how many bytes it took, 0 at the end. */
int font_next(const Font *f, const u8 *s, const u8 *end, FontChar *out);
/* What a character reads as, in UTF-8. Returns the length, 0 if unknown. */
int font_text(const Font *f, const FontChar *c, char *out, int size);
int font_vertical(const Font *f);
void font_extent(const Font *f, float *ascent, float *descent); /* both positive */

/* Type 3: glyphs are little content streams. */
int font_is_type3(const Font *f);
const Obj *font_proc(const Font *f, u32 code);
KMat font_matrix(const Font *f);
const Obj *font_resources(const Font *f);

/* fontsubst.c: stand-ins from the installed fonts. */
typedef struct Subst {
    const KFont *font;
    int exact;     /* the very family that was asked for, or its metric clone */
    int weight, italic;
} Subst;
/* `name` is BaseFont; `flags` come from the descriptor, or -1. */
Subst subst_find(const char *name, int flags);
/* Glyph for a character in the substitute or in any other installed font. */
const KFont *subst_glyph(const Subst *s, u32 cp, int *glyph);
/* ENC_SYMBOL or ENC_DINGBATS for the two pictorial standard fonts, else 0. */
int subst_special(const char *name);

#endif
