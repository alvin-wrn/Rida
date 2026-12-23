/* Pages are rendered in squares, only those on screen and a few around it. */
#ifndef APP_TILES_H
#define APP_TILES_H

#include "doc/document.h"
#include "ui/ui.h"
#include "views/reading_style.h"

#define TILE 512

void tiles_frame_begin(const Recolor *c); /* how to repaint what is rendered from now on */
/* Draws the part of a page inside the clip. `r` is the page on screen, `scale`
 * physical pixels per page unit. What is not ready is requested, and meanwhile
 * covered with what there is at other scales. */
void tiles_draw(Document *d, int page, R r, float scale, u32 paper);
/* Requests without drawing: pages about to be reached. */
void tiles_prefetch(Document *d, int page, float w, float h, float scale, u32 paper, float from, float to);
void tiles_frame_end(void); /* cancels requests nobody wants any more */
void tiles_clear(void);
int tiles_pending(void);

#endif
