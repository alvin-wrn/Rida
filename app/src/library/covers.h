/* First pages shown in the library, rendered in the background on demand. */
#ifndef APP_COVERS_H
#define APP_COVERS_H

#include "library/library.h"
#include "render/gfx.h"

/* Call only for covers on screen. NULL until ready; *failed when it never will. */
GfxTexture *cover_get(const LibItem *it, int width_px, int height_px, int *failed);

#endif
