/* Text and links of the pages near the screen; selecting and searching. */
#ifndef APP_PAGETEXT_H
#define APP_PAGETEXT_H

#include "doc/document.h"
#include "ui/ui.h"

typedef struct TextRun {
    char *s;
    int chars;
    float x, y, w, h;
    int line_end;
} TextRun;

typedef struct PageLink {
    R r;
    int page;
    float y;
    char *uri;
} PageLink;

typedef struct PageText {
    int page;
    TextRun *runs;
    int n, cap;
    PageLink *links;
    int nlinks, clinks;
} PageText;

/* NULL until loaded, which this call sets in motion. */
const PageText *pagetext_get(Document *d, int page);
void pagetext_clear(void);
/* Blocking read, for workers. */
PageText *pagetext_load(Document *d, int page, int with_links);
void pagetext_free(PageText *t);

typedef struct TextPos { int page, run, ch; } TextPos;
int textpos_compare(TextPos a, TextPos b);
/* Position nearest to a point of the page. *exact says if it is over text. */
/* exact, if it is not NULL: whether the point is on the text itself */
TextPos pagetext_hit(const PageText *t, float x, float y, int *exact);
void pagetext_word(const PageText *t, TextPos p, TextPos *a, TextPos *b);
/* The whole line under a position. */
void pagetext_line(const PageText *t, TextPos p, TextPos *a, TextPos *b);
/* Position as a count of characters that are not spaces, and back. It does not
 * depend on how the text is broken into lines. */
int pagetext_index(const PageText *t, TextPos p);
TextPos pagetext_at(const PageText *t, int index, int end);
/* The file may have changed since a passage was marked: if it is not at [*a, *b)
 * any more, the nearest place where it is. 1 if it was moved. */
int pagetext_follow(const PageText *t, const char *quote, int *a, int *b);
/* Rectangle of characters [from, to) of a run. */
R pagetext_rect(const TextRun *r, int from, int to);
/* Appends the text between two positions that falls on this page. */
void pagetext_copy(const PageText *t, TextPos a, TextPos b, KBuf *out);

/* ---- search ---- */

typedef struct Match { int page, group; R r; } Match; /* group: number of the hit */
void search_start(Document *d, const char *text, int from_page);
void search_stop(void);
int search_running(void);
int search_hits(void);
int search_full(void);    /* there are more hits than are kept */
int search_no_text(void); /* finished, and the document has no text at all */
int search_matches(const Match **m); /* sorted by page */

#endif
