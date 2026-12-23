#include "ui/titlebar.h"

#include "core/i18n.h"
#include "platform/window.h"
#include "ui/icon.h"

static R bar, max_button, holes[24];
static int nholes;

void titlebar_widget(R r) {
    if (nholes < K_COUNT(holes)) holes[nholes++] = r;
}

TitlebarHit titlebar_hit(float x, float y) {
    if (window_is_fullscreen() || !r_has(bar, x, y)) return TITLEBAR_CLIENT;
    if (max_button.w > 0 && r_has(max_button, x, y)) return TITLEBAR_MAXIMIZE;
    for (int i = 0; i < nholes; i++)
        if (r_has(holes[i], x, y)) return TITLEBAR_CLIENT;
    return TITLEBAR_DRAG;
}

static int button(const char *name, R r, const char *icon, const char *tip, u32 bg, u32 fg) {
    float h;
    u32 id = ui_id(name, 0);
    int blocked = ui.blocked;
    ui.blocked = 0; /* a question must not keep the window from closing */
    int click = ui_click(id, r, &h);
    ui.blocked = blocked;
    ui.cursor = ui.hot == id ? UI_CURSOR_ARROW : ui.cursor;
    ui_fill(r, ui_alpha(bg, h), 0);
    ui_icon(r, icon, 20, ui_mix(theme.muted, fg, h));
    if (ui.hot == id) ui_tooltip(r, tip);
    titlebar_widget(r);
    return click;
}

R titlebar(R *r, int *logo) {
    bar = r_top(r, TITLEBAR_HEIGHT);
    R in = bar;
    nholes = 0;
    max_button = r_make(0, 0, 0, 0);
    if (button("win.close", r_right(&in, 46), ICON_CLOSE, T(CLOSE), theme.danger, theme.on_danger)) window_close();
    if (window_is_resizable()) {
        R m = r_right(&in, 46);
        int zoomed = window_is_maximized();
        if (button("win.max", m, zoomed ? ICON_RESTORE : ICON_MAXIMIZE, zoomed ? T(RESTORE) : T(MAXIMIZE), theme.hover, theme.text))
            window_toggle_maximize();
        max_button = m;
    }
    if (button("win.min", r_right(&in, 46), ICON_MINIMIZE, T(MINIMIZE), theme.hover, theme.text)) window_minimize();

    R l = r_left(&in, 52);
    if (logo) {
        float h;
        *logo = ui_click(ui_id("win.logo", 0), l, &h);
        titlebar_widget(l);
    }
    ui_logo(r_center(l, 22, 22), theme.accent);
    return in;
}
