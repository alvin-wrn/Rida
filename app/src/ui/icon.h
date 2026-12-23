#ifndef APP_ICON_H
#define APP_ICON_H

#include "ui/icons.h"
#include "ui/ui.h"

/* Draws a stroked 24x24 icon centred in r at `size`. */
void ui_icon(R r, const char *path, float size, u32 color);
void ui_logo(R r, u32 color); /* fits r, keeping proportions */

#endif
