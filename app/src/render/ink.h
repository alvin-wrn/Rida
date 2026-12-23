/*
 * Lines drawn over a page: freehand strokes, sharp at any zoom.
 *
 * The strokes of a surface are given again every frame, as everything else in
 * the interface, but they are only painted when they change. Coverage comes from
 * the distance to the line, so there are no seams between segments.
 */
#ifndef APP_INK_H
#define APP_INK_H

#include "rida/extension.h"
#include "ui/ui.h"

void ink_begin(u64 surface); /* one page of one layer */
void ink_stroke(const RidaStroke *s);
/* Shows them. `page` is the whole page on the screen; what is out of the clip
 * is not even looked at. */
void ink_end(R page, float zoom);
void ink_frame_end(void); /* lets go of what is no longer seen */

#endif