/*
 * Immediate-mode interface. Every frame the views call these functions from top
 * to bottom; widgets draw themselves and return what the reader did with them.
 *
 * Units are device-independent pixels; drawing snaps to physical pixels.
 * Style rule: no borders and no divider lines. Containers are told apart by the
 * tone of their background, and every icon is an SVG path (ui/icons.h).
 */
#ifndef APP_UI_H
#define APP_UI_H

#include "core/theme.h"
#include "kit/base.h"
#include "render/gfx.h"

/* ---- rectangles, cut from the edges to lay things out ---- */

typedef struct R { float x, y, w, h; } R;
static inline R r_make(float x, float y, float w, float h) {
    R r = {x, y, w, h};
    return r;
}
static inline R r_union(R a, R b) {
    float x = K_MIN(a.x, b.x), y = K_MIN(a.y, b.y);
    return r_make(x, y, K_MAX(a.x + a.w, b.x + b.w) - x, K_MAX(a.y + a.h, b.y + b.h) - y);
}
static inline int r_has(R r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
R r_inset(R r, float dx, float dy);
R r_top(R *r, float h);    /* cut and return */
R r_bottom(R *r, float h);
R r_left(R *r, float w);
R r_right(R *r, float w);
R r_center(R r, float w, float h);

/* ---- state ---- */

typedef struct UiKey { int vk, mods; } UiKey; /* mods: RIDA_MOD_* */

typedef struct Ui {
    float w, h, scale;
    double time;          /* seconds */
    float dt;
    float mx, my;         /* mouse, -1 when outside */
    int down, pressed, released, right_pressed, middle_pressed, middle_released, clicks;
    float wheel, wheel_x; /* notches */
    int ctrl, shift, alt;
    UiKey keys[32];
    int nkeys;
    u32 chars[64];
    int nchars;
    u32 hot, active, focus;
    float opacity;        /* of the large backgrounds, never of what is on them */
    int cursor;           /* UI_CURSOR_* */
    int animating;        /* another frame is wanted */
    int blocked;          /* > 0 while something modal covers what is being drawn */
    GfxFrame frame;
} Ui;
extern Ui ui;

enum { UI_CURSOR_ARROW, UI_CURSOR_HAND, UI_CURSOR_TEXT, UI_CURSOR_CROSS, UI_CURSOR_MOVE };

void ui_begin(void);
void ui_end(void);
void ui_redraw(void); /* ask for a frame, from the UI thread */

u32 ui_id(const char *name, int index);
/* Consumes the key press so that nothing else reacts to it. */
int ui_key(int vk, int mods);
void ui_send_key(int vk, int mods); /* as if it had been pressed, in the next frame */
/* Value that eases towards `target` (0..1), remembered per id. */
float ui_anim(u32 id, float target, float speed);

/* ---- drawing ---- */

void ui_clip_push(R r);
void ui_clip_pop(void);
R ui_clip(void);
int ui_visible(R r);
void ui_fill(R r, u32 color, float radius);
/* A background whose height is not known until what is on it has been drawn. */
int ui_fill_open(R r, u32 color, float radius); /* r.h is ignored */
void ui_fill_close(int open, float h);
void ui_ground(R r, u32 color); /* a large background: lets the desktop through if asked to */
void ui_shadow(R r, float radius, float blur, float alpha);
/* What is drawn in between is described now, so that it gets the mouse and the
 * keys first, but it is shown on top, where ui_lift_show is called. */
void ui_lift_begin(void);
void ui_lift_end(int keep); /* 0: it was only to measure it */
void ui_lift_show(void);
void ui_image(R r, GfxTexture *t, float radius, float alpha);
u32 ui_mix(u32 a, u32 b, float t);
u32 ui_alpha(u32 color, float a);

typedef enum { UI_LEFT, UI_CENTER, UI_RIGHT } UiAlign;
typedef struct UiFont { float size; int weight, mono, italic; } UiFont;
extern const UiFont FONT_TITLE, FONT_HEADING, FONT_BODY, FONT_STRONG, FONT_SMALL, FONT_MONO;

/* Family for all of the text but the monospaced one; "" = the usual. 0 if it
 * cannot be used, and then the usual one stays. */
int ui_font(const char *family);
float ui_text_width(const char *s, UiFont f);
float ui_text_width_n(const char *s, size_t n, UiFont f);
float ui_line_height(UiFont f);
/* One line, vertically centred, cut with an ellipsis if it does not fit. */
void ui_text(R r, const char *s, UiFont f, u32 color, UiAlign align);
/* Wrapped text from the top of r; returns the height used. max_lines 0 = all. */
float ui_text_wrap(R r, const char *s, UiFont f, u32 color, int max_lines);
float ui_text_measure(float width, const char *s, UiFont f, int max_lines);
/* First line of s when it wraps at w: its length, and where the next starts. */
size_t ui_text_break(const char *s, UiFont f, float w, const char **rest);
void ui_text_n(R r, const char *s, size_t n, UiFont f, u32 color);
struct Formula;
void ui_formula(const struct Formula *f, float x, float baseline, u32 color);

/* ---- widgets ---- */

/* Plain clickable area. *hover goes from 0 to 1 smoothly. Returns 1 on click. */
int ui_click(u32 id, R r, float *hover);
typedef enum { BTN_NORMAL, BTN_PRIMARY, BTN_QUIET } BtnStyle;
int ui_button(u32 id, R r, const char *label, BtnStyle style, int enabled);
float ui_button_width(const char *label);
int ui_icon_button(u32 id, R r, const char *icon, const char *tip, int selected);
int ui_toggle(u32 id, R r, int *on);
int ui_slider(u32 id, R r, float *v, float min, float max);
int ui_segments(u32 id, R r, const char *const *labels, int n, int *index);
int ui_text_field(u32 id, R r, char *buf, int size, const char *hint, const char *icon);
/* Several lines (textarea.c). It wraps, scrolls, and undoes. */
int ui_text_area(u32 id, R r, char *buf, int size, const char *hint);
float ui_text_area_height(float width, const char *text);
int ui_typing(void); /* a field or an area has the keyboard */
void ui_tab_stop(u32 id); /* for widgets: Tab reaches it */
void ui_focus(u32 id);
int ui_keys_taken(void); /* a text field, or whatever Tab chose, has the keyboard */
void ui_spinner(R r, u32 color);
void ui_progress(R r, float value);
void ui_tooltip(R anchor, const char *text);

typedef struct UiScroll {
    float y, target, content;
    float grab;
} UiScroll;
/* Content is drawn between begin and end, starting at r.y - s->y. */
void ui_scroll_begin(u32 id, R r, UiScroll *s);
void ui_scroll_end(u32 id, R r, UiScroll *s, float content);
/* Upright, or lying down if the track is wider than tall. */
int ui_scrollbar(u32 id, R track, float *pos, float page, float total);
/* Pressing the wheel over r moves it: 1 while it does, and how much. Lists made
 * with ui_scroll_begin have it already. */
int ui_pan(u32 id, R r, int across, int down, float *dx, float *dy);
int ui_panning(void);
void ui_pan_stop(void);

/* Message at the bottom that goes away by itself. */
void ui_toast(const char *text);
int ui_toast_shown(void); /* one is still there */
/* The same with something to do about it, for as long as it is there. */
void ui_toast_offer(const char *text, const char *label, void (*fn)(void *user), void *user);

/* ---- menus and questions (menu.c), over everything else ---- */

typedef struct UiMenuItem {
    const char *icon, *label, *keys; /* keys: the shortcut, only to show it */
    int id, checked, danger;
    int gap; /* some air above it, to tell groups apart */
} UiMenuItem;
typedef void (*UiMenuFn)(int id, void *user);
#define UI_MENU_MOST 250
/* What is given is copied. */
void ui_menu(float x, float y, const UiMenuItem *v, int n, UiMenuFn fn, void *user);
/* fn is only called if the answer is yes. */
void ui_ask(const char *title, const char *text, const char *yes, int danger, void (*fn)(const char *none, void *user), void *user);
void ui_ask_text(const char *title, const char *yes, const char *value, void (*fn)(const char *text, void *user), void *user);

#endif
