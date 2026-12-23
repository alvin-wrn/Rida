/*
 * Moving by pressing the wheel: the farther the pointer is from where it was
 * pressed, the faster it goes. A short press leaves it on until the next one;
 * held while moving, it stops when the wheel is let go.
 */
#include "ui/icon.h"
#include "ui/parts.h"

#include <math.h>

#define STILL 12.0f /* around the mark nothing moves */

static struct {
    u32 id;          /* 0 = off */
    float x, y;      /* where it was pressed */
    float mx, my;    /* last known pointer: it may have left the window */
    int held, moved, seen, across, down;
} pan;

int ui_panning(void) { return pan.id != 0; }
void ui_pan_stop(void) { pan.id = 0; }

/* Before anything is drawn. Whatever is pressed only ends it. */
int pan_frame(void) {
    if (!pan.id) return 0;
    int others = ui.pressed || ui.right_pressed || ui.nkeys || ui.wheel != 0 || ui.wheel_x != 0;
    if (ui.mx >= 0) pan.mx = ui.mx, pan.my = ui.my;
    if (fabsf(pan.mx - pan.x) + fabsf(pan.my - pan.y) > STILL) pan.moved = 1;
    if (!pan.seen || others || ui.middle_pressed || (ui.middle_released && pan.held && pan.moved)) {
        if (others || ui.middle_pressed) ui.pressed = ui.down = ui.right_pressed = ui.middle_pressed = 0;
        ui.nkeys = 0;
        ui.wheel = ui.wheel_x = 0;
        pan.id = 0;
        return 0;
    }
    if (ui.middle_released) pan.held = 0;
    pan.seen = 0;
    return 1;
}

static float speed(float d) {
    float k = fabsf(d) - STILL;
    if (k <= 0) return 0;
    k = 5 * k + 0.05f * k * k;
    return d < 0 ? -k : k;
}

int ui_pan(u32 id, R r, int across, int down, float *dx, float *dy) {
    R c = ui_clip();
    *dx = *dy = 0;
    if (!pan.id && !ui.blocked && ui.middle_pressed && (across || down) && r_has(r, ui.mx, ui.my) && r_has(c, ui.mx, ui.my)) {
        pan.id = id;
        pan.x = pan.mx = ui.mx;
        pan.y = pan.my = ui.my;
        pan.held = 1;
        pan.moved = 0;
        ui.middle_pressed = 0;
    }
    if (pan.id != id) return 0;
    pan.seen = 1;
    pan.across = across;
    pan.down = down;
    if (across) *dx = speed(pan.mx - pan.x) * ui.dt;
    if (down) *dy = speed(pan.my - pan.y) * ui.dt;
    ui.animating = 1;
    return 1;
}

void pan_draw(void) {
    if (!pan.id) return;
    R r = r_make(pan.x - 17, pan.y - 17, 34, 34);
    ui_shadow(r, 17, 12, 0.4f);
    ui_fill(r, ui_alpha(theme.raised, 0.96f), 17);
    ui_icon(r, pan.across && pan.down ? ICON_PAN : pan.across ? ICON_PAN_ACROSS : ICON_PAN_DOWN, 24, theme.accent);
    ui.cursor = UI_CURSOR_MOVE;
}
