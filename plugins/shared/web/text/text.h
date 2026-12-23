/* What shaping is made of. Private to web/text. */
#ifndef WEB_TEXT_H
#define WEB_TEXT_H

#include "web/layout/box.h"
#include "web/text/unicode.h"

/* bidi.c: levels of UAX 9 for the atoms of a block. Returns the direction of
 * its first paragraph (1 = right to left). */
int web_bidi(const Box *block, const Inline *in, const Atom *v, int n, u8 *levels);

/* features.c */
typedef struct Shaping Shaping; /* a font ready for a style, see k_shaper_new */
const KShaper *web_shaper(WebDoc *d, const Style *s, int face, KScript script, const char *lang, int rtl);
int web_face_has(WebDoc *d, int face, u32 tag);   /* a feature, for Latin text */
int web_face_contextual(WebDoc *d, int face);     /* its letters depend on their neighbours */
static inline int web_wants_features(const Style *s) {
    return s->font_features.n || s->var_numeric || s->var_position || s->var_east_asian || s->no_liga & ~1 || s->font_caps > CAPS_ALL_SMALL;
}

/* words.c: where text without spaces may be cut. Sets ok[i] when a line may
 * start at cp[i]. */
int web_needs_words(u32 cp);
void web_words(const u32 *cp, int n, u8 *ok);

/* hyphen.c: bit i set = the word may be cut before its letter i. */
u64 web_hyphens(const char *lang, const u32 *lower, int n);
void web_hyphen_patterns(const char *lang, const char *text, size_t n); /* adds a language, in the format of TeX */

#endif