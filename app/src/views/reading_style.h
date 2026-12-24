/* How the reader likes pages to look. Kept in the settings; UI thread only. */
#ifndef APP_READING_STYLE_H
#define APP_READING_STYLE_H

#include "rida/format.h"
#include "ui/ui.h"

/* AUTO is the colour of the document itself: white for pages with a fixed
 * design, the theme's paper for text that adapts to the window. */
typedef enum { SHEET_AUTO, SHEET_WHITE, SHEET_SEPIA, SHEET_GREY, SHEET_NIGHT, SHEET_SUN, SHEET_CUSTOM, SHEETS } Sheet;
typedef enum { SPREAD_ONE, SPREAD_TWO, SPREAD_COVER } Spread; /* COVER: the first page goes alone */

typedef struct ReadingStyle {
    int sheet;
    u32 paper, ink;       /* SHEET_CUSTOM */
    float contrast;       /* 0..1, more than the document has */
    float dim, warmth;    /* 0..1, over the whole window */
    int spread, paged;
    int sheets;           /* text that scrolls is cut in sheets, with the desk between them */
    char font[80];        /* "" = the book's */
    float line_height, margin, letter, word; /* 0 = the book's */
    int align;
    int remember, stats;  /* keep the position; measure reading time */
} ReadingStyle;

extern ReadingStyle style;

void style_load(void);
void style_save(void);
void style_colors(int sheet, int reflow, u32 *paper, u32 *ink, u32 *link);
void style_layout(RidaLayout *l); /* fills the typographic preferences */
void style_tint(R r);             /* dimmer and warmer light */

/* Repaints a rendered page, white paper and black ink, in other colours. */
typedef struct Recolor { int on; u32 paper, ink; float contrast; } Recolor;
Recolor style_recolor(int reflow);
void recolor_pixels(u32 *px, int n, const Recolor *c);

#endif
