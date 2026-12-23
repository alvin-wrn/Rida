/* One texture holding the coverage of every glyph and icon in use. */
#ifndef APP_ATLAS_H
#define APP_ATLAS_H

#include "kit/font.h"
#include "render/gfx.h"

typedef struct AtlasItem {
    int x, y, w, h;   /* in the atlas */
    int ox, oy;       /* from the pen or the icon's corner, physical pixels */
} AtlasItem;

/* Texture to draw items with; uploads what is new. */
GfxTexture *atlas_texture(void);
void atlas_flush(void);
/* `sub` is the horizontal position in quarters of a pixel. */
const AtlasItem *atlas_glyph(const KFont *f, int glyph, float px, int sub);
/* SVG path data in a box x box square, filled, or stroked when stroke > 0. */
const AtlasItem *atlas_icon(const char *path, float box, float stroke, float px);

#endif
