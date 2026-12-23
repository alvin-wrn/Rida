#include "ui/icon.h"

#include "render/atlas.h"

#include <math.h>

static void place(const AtlasItem *it, float x, float y, u32 color) {
    GfxTexture *t = atlas_texture();
    R c = ui_clip();
    GfxQuad q;
    if (!t || !it->w || !it->h) return;
    memset(&q, 0, sizeof(q));
    q.x = floorf(x * ui.scale + 0.5f) + (float)it->ox;
    q.y = floorf(y * ui.scale + 0.5f) + (float)it->oy;
    q.w = (float)it->w;
    q.h = (float)it->h;
    q.u0 = (float)it->x / (float)t->w;
    q.v0 = (float)it->y / (float)t->h;
    q.u1 = (float)(it->x + it->w) / (float)t->w;
    q.v1 = (float)(it->y + it->h) / (float)t->h;
    q.clip[0] = floorf(c.x * ui.scale + 0.5f);
    q.clip[1] = floorf(c.y * ui.scale + 0.5f);
    q.clip[2] = floorf((c.x + c.w) * ui.scale + 0.5f);
    q.clip[3] = floorf((c.y + c.h) * ui.scale + 0.5f);
    q.color = color;
    q.kind = QUAD_GLYPH;
    gfx_push(&ui.frame, &q, t);
}

void ui_icon(R r, const char *path, float size, u32 color) {
    if (!path || !*path || !ui_visible(r)) return;
    place(atlas_icon(path, ICON_BOX, ICON_STROKE, size * ui.scale), r.x + (r.w - size) / 2, r.y + (r.h - size) / 2, color);
}

void ui_logo(R r, u32 color) {
    float size = K_MIN(r.w, r.h);
    place(atlas_icon(LOGO, LOGO_BOX, 0, size * ui.scale), r.x + (r.w - size) / 2, r.y + (r.h - size) / 2, color);
}
