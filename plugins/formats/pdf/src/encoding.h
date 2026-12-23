/* Names of glyphs: what they mean and which codes stand for them. */
#ifndef PDF_ENCODING_H
#define PDF_ENCODING_H

#include "kit/base.h"

typedef enum { ENC_NONE, ENC_STANDARD, ENC_WIN, ENC_MAC, ENC_SYMBOL, ENC_DINGBATS } Encoding;

Encoding encoding_by_name(const char *pdf_name); /* ENC_NONE if unknown */
/* Glyph name of a code, or NULL. Not for ENC_SYMBOL and ENC_DINGBATS, which
 * only have a Unicode reading here. */
const char *encoding_glyph(Encoding e, int code);
u32 encoding_unicode(Encoding e, int code);      /* 0 = nothing */
int encoding_mac_code(const char *glyph_name);   /* -1 */

/* First code point a glyph name stands for; 0 when the name says nothing. */
u32 glyph_unicode(const char *name);
/* All of them, as UTF-8 ("f_i" is two). Returns the length, 0 if unknown. */
int glyph_text(const char *name, char *out, int size);

#endif
