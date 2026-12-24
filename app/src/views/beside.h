/* Where to put a box about something, without covering it. */
#ifndef APP_BESIDE_H
#define APP_BESIDE_H

#include "ui/ui.h"

/* A box of w x h inside view: in a margin of the page if there is room, or below,
 * above or next to what it is about; if nothing is free, where it covers the least.
 * *side is the place it got the last time, which it keeps while it fits; -1 = none. */
R beside(R view, R page, R about, float w, float h, int *side);

#endif
