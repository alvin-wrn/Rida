#include "ui/parts.h"

#include "platform/window.h"
#include "render/atlas.h"

#include <math.h>

Ui ui;

#define MAX_CLIPS 32
static R clips[MAX_CLIPS];
static int nclips;

typedef struct Anim { u32 id; float v; double seen; } Anim;
static Anim anims[1024];

static GfxFrame lifted; /* see ui_lift_begin */
static int lift_from;

/* ---- rectangles ---- */

R r_inset(R r, float dx, float dy) {
    return r_make(r.x + dx, r.y + dy, K_MAX(r.w - 2 * dx, 0), K_MAX(r.h - 2 * dy, 0));
}
R r_top(R *r, float h) {
    h = K_CLAMP(h, 0, r->h);
    R c = r_make(r->x, r->y, r->w, h);
    r->y += h;
    r->h -= h;
    return c;
}
R r_bottom(R *r, float h) {
    h = K_CLAMP(h, 0, r->h);
    r->h -= h;
    return r_make(r->x, r->y + r->h, r->w, h);
}
R r_left(R *r, float w) {
    w = K_CLAMP(w, 0, r->w);
    R c = r_make(r->x, r->y, w, r->h);
    r->x += w;
    r->w -= w;
    return c;
}
R r_right(R *r, float w) {
    w = K_CLAMP(w, 0, r->w);
    r->w -= w;
    return r_make(r->x + r->w, r->y, w, r->h);
}
R r_center(R r, float w, float h) { return r_make(r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h); }

/* ---- frame ---- */

static UiKey sent[8];
static int nsent;

void ui_send_key(int vk, int mods) {
    UiKey k = {vk, mods};
    if (nsent < K_COUNT(sent)) sent[nsent++] = k;
    ui_redraw();
}

void ui_begin(void) {
    ui.frame.n = 0;
    ui.frame.clear = theme.window;
    lifted.n = 0;
    ui.cursor = UI_CURSOR_ARROW;
    ui.animating = 0;
    ui.hot = 0;
    for (int i = 0; i < nsent && ui.nkeys < K_COUNT(ui.keys); i++) ui.keys[ui.nkeys++] = sent[i];
    nsent = 0;
    ui.blocked = pan_frame() || menus_open() || toast_over();
    nclips = 0;
    /* the background, the only place where the window itself is painted */
    ui_ground(r_make(0, 0, ui.w + 1, ui.h + 1), theme.window);
}

void ui_end(void) {
    if (ui.released) ui.active = 0;
    if (ui.pressed && !ui.hot) ui.focus = 0;
}

void ui_redraw(void) { InvalidateRect(window_handle(), NULL, FALSE); }

u32 ui_id(const char *name, int index) {
    u32 h = (u32)k_hash(name, strlen(name), (u64)(index + 1));
    return h ? h : 1;
}

int ui_key(int vk, int mods) {
    if (ui.blocked) return 0;
    for (int i = 0; i < ui.nkeys; i++)
        if (ui.keys[i].vk == vk && ui.keys[i].mods == mods) {
            ui.keys[i].vk = 0;
            return 1;
        }
    return 0;
}

float ui_anim(u32 id, float target, float speed) {
    Anim *a = NULL, *oldest = NULL;
    for (u32 i = 0; i < 8; i++) {
        Anim *c = &anims[(id + i) % K_COUNT(anims)];
        if (c->id == id) {
            a = c;
            break;
        }
        if (!oldest || c->seen < oldest->seen) oldest = c;
    }
    if (!a) {
        a = oldest;
        a->id = id;
        a->v = target; /* appears already settled */
    }
    a->seen = ui.time;
    if (a->v != target) {
        a->v += (target - a->v) * (1 - expf(-ui.dt * speed));
        if (fabsf(a->v - target) < 0.01f) a->v = target;
        else ui.animating = 1;
    }
    return a->v;
}

/* ---- drawing ---- */

R ui_clip(void) { return nclips ? clips[nclips - 1] : r_make(0, 0, ui.w, ui.h); }

void ui_clip_push(R r) {
    R c = ui_clip();
    float x1 = K_MIN(c.x + c.w, r.x + r.w), y1 = K_MIN(c.y + c.h, r.y + r.h);
    r.x = K_MAX(c.x, r.x);
    r.y = K_MAX(c.y, r.y);
    r.w = K_MAX(x1 - r.x, 0);
    r.h = K_MAX(y1 - r.y, 0);
    if (nclips < MAX_CLIPS) clips[nclips++] = r;
}

void ui_clip_pop(void) {
    if (nclips) nclips--;
}

int ui_visible(R r) {
    R c = ui_clip();
    return r.x < c.x + c.w && r.x + r.w > c.x && r.y < c.y + c.h && r.y + r.h > c.y;
}

static float snap(float v) { return floorf(v * ui.scale + 0.5f); }

static void quad(GfxQuad *q, R r, u32 color, QuadKind kind) {
    R c = ui_clip();
    memset(q, 0, sizeof(*q));
    q->x = snap(r.x);
    q->y = snap(r.y);
    q->w = snap(r.x + r.w) - q->x;
    q->h = snap(r.y + r.h) - q->y;
    q->u1 = q->v1 = 1;
    q->clip[0] = snap(c.x);
    q->clip[1] = snap(c.y);
    q->clip[2] = snap(c.x + c.w);
    q->clip[3] = snap(c.y + c.h);
    q->color = color;
    q->kind = (float)kind;
}

void ui_fill(R r, u32 color, float radius) {
    GfxQuad q;
    if (!(color >> 24) || !ui_visible(r)) return;
    quad(&q, r, color, QUAD_RECT);
    q.radius = K_MIN(radius * ui.scale, K_MIN(q.w, q.h) / 2);
    gfx_push(&ui.frame, &q, NULL);
}

int ui_fill_open(R r, u32 color, float radius) {
    int at = ui.frame.n;
    r.h = 1e6f;
    ui_fill(r, color, radius);
    if (ui.frame.n == at) return -1;
    ui.frame.quads[at].radius = radius * ui.scale;
    return at;
}

void ui_fill_close(int at, float h) {
    if (at < 0) return;
    GfxQuad *q = &ui.frame.quads[at];
    q->h = floorf(h * ui.scale + 0.5f);
    q->radius = K_MIN(q->radius, K_MIN(q->w, q->h) / 2);
}

void ui_lift_begin(void) { lift_from = ui.frame.n; }

void ui_lift_end(int keep) {
    for (int i = lift_from; i < ui.frame.n && keep; i++) gfx_push(&lifted, &ui.frame.quads[i], ui.frame.textures[i]);
    ui.frame.n = lift_from;
}

void ui_lift_show(void) {
    for (int i = 0; i < lifted.n; i++) gfx_push(&ui.frame, &lifted.quads[i], lifted.textures[i]);
    lifted.n = 0;
}

void ui_ground(R r, u32 color) { ui_fill(r, ui_alpha(color, ui.opacity), 0); }

void ui_shadow(R r, float radius, float blur, float alpha) {
    GfxQuad q;
    quad(&q, r, ui_alpha(theme.shadow, alpha), QUAD_SHADOW);
    q.radius = radius * ui.scale;
    q.blur = blur * ui.scale;
    gfx_push(&ui.frame, &q, NULL);
}

void ui_image(R r, GfxTexture *t, float radius, float alpha) {
    GfxQuad q;
    if (!t || !ui_visible(r)) return;
    quad(&q, r, (u32)(K_CLAMP(alpha, 0, 1) * 255 + 0.5f) << 24 | 0xFFFFFF, QUAD_IMAGE);
    q.radius = radius * ui.scale;
    gfx_push(&ui.frame, &q, t);
}

u32 ui_mix(u32 a, u32 b, float t) {
    u32 k = (u32)(K_CLAMP(t, 0, 1) * 256), o = 0;
    for (int s = 0; s < 32; s += 8) o |= (((a >> s & 255) * (256 - k) + (b >> s & 255) * k) >> 8) << s;
    return o;
}

u32 ui_alpha(u32 c, float a) { return (u32)((float)(c >> 24) * K_CLAMP(a, 0, 1) + 0.5f) << 24 | (c & 0xFFFFFF); }
