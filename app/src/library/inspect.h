/* Reads documents in the background: what they say of themselves, and counts. */
#ifndef APP_INSPECT_H
#define APP_INSPECT_H

#include "library/books.h"

/* Every frame: asks for the title and author of library files, one by one. */
void inspect_step(void);
void inspect_restart(void); /* the library changed */

/* Counts pages, paragraphs, words and letters, unless it is already done. */
void inspect_count(Book *b);
int inspect_counting(const Book *b);
int inspect_progress(void); /* percent of the count under way */
void inspect_stop(void);    /* when closing */

#endif
