#include "render/atlas.h"

#include <math.h>

#define SIZE 1024
#define SLOTS 8192 /* power of two */

typedef struct Slot {
    u64 key;
    AtlasItem item;
} Slot;

static u8 *px;
static Slot slots[SLOTS];
static int used, shelf_x, shelf_y, shelf_h;
static KRect fresh; /* not uploaded yet */
static GfxTexture *tex;
static u32 generation;

static void reset(void) {
    if (!px) px = k_alloc(SIZE * SIZE);
    memset(px, 0, SIZE * SIZE);
    memset(slots, 0, sizeof(slots));
    used = shelf_x = shelf_h = 0;
    shelf_y = 1;
    KRect all = {0, 0, SIZE, SIZE};
    fresh = all;
}

GfxTexture *atlas_texture(void) {
    if (generation != gfx_generation()) { /* first use, or the device changed */
        tex = NULL;
        generation = gfx_generation();
        reset();
    }
    if (!tex) tex = gfx_texture_new(SIZE, SIZE, 1, 0, NULL, 0);
    return tex;
}

void atlas_flush(void) {
    if (!tex || fresh.x1 <= fresh.x0) return;
    gfx_texture_update(tex, fresh, px + fresh.y0 * SIZE + fresh.x0, SIZE);
    memset(&fresh, 0, sizeof(fresh));
}

static Slot *find(u64 key) {
    u32 i = (u32)key & (SLOTS - 1);
    while (slots[i].key && slots[i].key != key) i = (i + 1) & (SLOTS - 1);
    return &slots[i];
}

static const AtlasItem *insert(u64 key, const KPath *p, KMat m, int evenodd) {
    float b[4];
    AtlasItem it;
    memset(&it, 0, sizeof(it));
    KPath t = {0};
    k_path_append(&t, p, m);
    if (k_path_bounds(&t, b)) {
        it.ox = (int)floorf(b[0]);
        it.oy = (int)floorf(b[1]);
        it.w = K_CLAMP((int)ceilf(b[2]) - it.ox, 0, 512);
        it.h = K_CLAMP((int)ceilf(b[3]) - it.oy, 0, 512);
    }
    if (it.w && it.h) {
        if (shelf_x + it.w + 1 > SIZE) {
            shelf_x = 0;
            shelf_y += shelf_h + 1;
            shelf_h = 0;
        }
        if (shelf_y + it.h + 1 > SIZE || used > SLOTS / 2) {
            /* Full. Quads already in this frame may show a wrong glyph once;
             * the new texture version makes the next frame repaint them. */
            reset();
        }
        it.x = shelf_x;
        it.y = shelf_y;
        shelf_x += it.w + 1;
        shelf_h = K_MAX(shelf_h, it.h);
        KMat o = k_mat(1, 0, 0, 1, -(float)it.ox, -(float)it.oy);
        k_raster_alpha(&t, o, evenodd, px + it.y * SIZE + it.x, it.w, it.h, SIZE);
        if (fresh.x1 <= fresh.x0) {
            KRect r = {it.x, it.y, it.x + it.w, it.y + it.h};
            fresh = r;
        } else {
            fresh.x0 = K_MIN(fresh.x0, it.x), fresh.y0 = K_MIN(fresh.y0, it.y);
            fresh.x1 = K_MAX(fresh.x1, it.x + it.w), fresh.y1 = K_MAX(fresh.y1, it.y + it.h);
        }
    }
    k_path_free(&t);
    Slot *s = find(key);
    s->key = key;
    s->item = it;
    used++;
    return &s->item;
}

const AtlasItem *atlas_glyph(const KFont *f, int glyph, float size, int sub) {
    atlas_texture();
    struct { u32 font; int glyph; float px; int sub; } k = {f->id, glyph, size, sub};
    u64 key = k_hash(&k, sizeof(k), 1) | 1;
    Slot *s = find(key);
    if (s->key) return &s->item;
    KPath p = {0};
    k_font_outline(f, glyph, &p);
    const AtlasItem *it = insert(key, &p, k_mat(size, 0, 0, -size, (float)sub / 4, 0), 0);
    k_path_free(&p);
    return it;
}

const AtlasItem *atlas_icon(const char *path, float box, float stroke, float size) {
    atlas_texture();
    struct { float box, stroke, px, pad; } k = {box, stroke, size, 0};
    u64 key = k_hash(&k, sizeof(k), k_hash(path, strlen(path), 2)) | 1;
    Slot *s = find(key);
    if (s->key) return &s->item;
    KPath p = {0}, o = {0};
    float scale = size / box;
    k_path_svg(&p, path);
    if (stroke > 0) {
        KStroke st = {stroke, 0, K_CAP_ROUND, K_JOIN_ROUND, NULL, 0, 0};
        k_path_stroke(&o, &p, &st, scale);
    }
    const AtlasItem *it = insert(key, stroke > 0 ? &o : &p, k_mat(scale, 0, 0, scale, 0, 0), 0);
    k_path_free(&p);
    k_path_free(&o);
    return it;
}
