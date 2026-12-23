/* Finding in a page a text that somebody has quoted from it. Any thread. */
#ifndef APP_AI_QUOTE_H
#define APP_AI_QUOTE_H

#include "doc/pagetext.h"

/* Capitals, blanks, ends of line, hyphens and the shape of quotation marks do
 * not count: an agent does not copy them as they are in the page. */
typedef struct Folded { u32 *c; int *at; int n, cap; } Folded; /* at: characters before it, blanks excluded */
void folded_page(Folded *f, const PageText *t);
void folded_text(Folded *f, const char *s);
void folded_free(Folded *f);
int folded_find(const Folded *in, const Folded *what, int from); /* index in c, -1 */

/* From the start of the quote number `which` to its end or, if there is `until`,
 * to the end of the first one of these after it. a and b are as in Highlight.
 * Returns how many times the quote is in the page, and 0 if it could not be. */
int quote_find(const PageText *t, const char *quote, const char *until, int which, int *a, int *b);
void quote_copy(const PageText *t, int a, int b, KBuf *out); /* the text between them */

#endif
