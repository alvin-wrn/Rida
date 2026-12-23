/* Deduces a table of contents for documents that come without one. */
#ifndef APP_HEADINGS_H
#define APP_HEADINGS_H

#include "doc/document.h"

typedef struct Heading { char *title; int level, page; float y; } Heading;

/* Blocking. Returns how many; free the titles and the array with k_free. */
int headings_find(Document *d, Heading **out, const volatile LONG *cancel);

#endif
