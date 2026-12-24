/*
 * Menus and questions. While one is open nothing under it gets the mouse or the
 * keys. They are drawn at the end of the frame, and what was chosen is told
 * then, so it may open another.
 */
#include "core/i18n.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "ui/parts.h"

#include <math.h>

#define ROW 34.0f
#define GAP 9.0f

typedef struct Entry { char label[120], keys[24]; const char *icon; int id, checked, danger, gap; } Entry;

static struct {
    Entry v[UI_MENU_MOST];
    int n, at, fresh, inside; /* at: chosen with the keyboard */
    float x, y;
    UiScroll scroll;
    UiMenuFn fn;
    void *user;
} menu;

static struct {
    int open, fresh, danger, has_text;
    char title[160], text[600], yes[60], value[300];
    void (*fn)(const char *value, void *user);
    void *user;
} ask;

int menus_open(void) { return menu.n > 0 || ask.open; }

void ui_menu(float x, float y, const UiMenuItem *v, int n, UiMenuFn fn, void *user) {
    menu.n = K_MIN(n, UI_MENU_MOST);
    for (int i = 0; i < menu.n; i++) {
        Entry *e = &menu.v[i];
        k_strlcpy(e->label, v[i].label, sizeof(e->label));
        k_strlcpy(e->keys, v[i].keys ? v[i].keys : "", sizeof(e->keys));
        e->icon = v[i].icon;
        e->id = v[i].id, e->checked = v[i].checked, e->danger = v[i].danger, e->gap = i && v[i].gap;
    }
    menu.at = -1;
    menu.fresh = 1;
    menu.inside = 0;
    menu.x = x, menu.y = y;
    menu.scroll.y = menu.scroll.target = menu.scroll.content = 0;
    menu.fn = fn, menu.user = user;
    ui_redraw();
}

static void menu_draw(void) {
    float w = 180, h = 12;
    int chosen = -1;
    for (int i = 0; i < menu.n; i++) {
        const Entry *e = &menu.v[i];
        w = K_MAX(w, 40 + ui_text_width(e->label, FONT_BODY) + (*e->keys ? 28 + ui_text_width(e->keys, FONT_SMALL) : 0) + (e->checked ? 26 : 0) + 24);
        h += ROW + (e->gap ? GAP : 0);
    }
    w = K_MIN(w, 380);
    float full = h;
    h = K_MIN(h, ui.h - 16);
    R box = r_make(menu.x, menu.y, w, h);
    if (box.x + w > ui.w - 8) box.x = K_MAX(menu.x - w, 8);
    if (box.y + h > ui.h - 8) box.y = K_MAX(menu.y - h, 8);
    box.x = K_CLAMP(box.x, 8, K_MAX(ui.w - w - 8, 8));
    box.y = K_CLAMP(box.y, 8, K_MAX(ui.h - h - 8, 8));
    ui_shadow(box, 11, 20, 0.45f);
    ui_fill(box, theme.raised, 11);
    int over = r_has(box, ui.mx, ui.my);
    if (ui.pressed || ui.right_pressed || over) ui.hot = ui_id("menu", 0); /* so that the focus stays where it is */
    if (!menu.fresh) {
        if (ui_key(VK_ESCAPE, 0) || ((ui.pressed || ui.right_pressed || ui.middle_pressed) && !over)) {
            menu.n = 0;
            ui_redraw();
            return;
        }
        if (ui.pressed) menu.inside = 1;
        int by = ui_key(VK_DOWN, 0) - ui_key(VK_UP, 0);
        if (by) menu.at = menu.at < 0 ? (by > 0 ? 0 : menu.n - 1) : (menu.at + by + menu.n) % menu.n;
        if (menu.at >= 0 && (ui_key(VK_RETURN, 0) || ui_key(VK_SPACE, 0))) chosen = menu.at;
    }
    static float mx, my;
    int moved = ui.mx != mx || ui.my != my;
    mx = ui.mx, my = ui.my;
    ui_scroll_begin(ui_id("menu.scroll", 0), box, &menu.scroll);
    float y = box.y + 6 - menu.scroll.y;
    for (int i = 0; i < menu.n; i++) {
        const Entry *e = &menu.v[i];
        if (e->gap) y += GAP;
        R row = r_make(box.x + 6, y, w - 12, ROW), in = row;
        y += ROW;
        if (over && r_has(row, ui.mx, ui.my)) {
            if (moved) menu.at = i;
            ui.cursor = UI_CURSOR_HAND;
            if (ui.released && menu.inside) chosen = i;
        }
        u32 fg = e->danger ? theme.danger : theme.text;
        if (i == menu.at) ui_fill(row, e->danger ? ui_alpha(theme.danger, 0.14f) : theme.hover, 7);
        R pic = r_left(&in, 34);
        if (e->icon) ui_icon(pic, e->icon, 18, e->danger ? fg : theme.muted);
        r_right(&in, 10);
        if (e->checked) ui_icon(r_right(&in, 22), ICON_CHECK, 17, theme.accent);
        if (*e->keys) ui_text(r_right(&in, ui_text_width(e->keys, FONT_SMALL) + 6), e->keys, FONT_SMALL, theme.muted, UI_RIGHT);
        ui_text(in, e->label, FONT_BODY, fg, UI_LEFT);
    }
    ui_scroll_end(ui_id("menu.scroll", 0), box, &menu.scroll, full);
    if (ui.released) menu.inside = 0;
    menu.fresh = 0;
    if (chosen < 0) return;
    menu.n = 0;
    ui_redraw();
    menu.fn(menu.v[chosen].id, menu.user);
}

/* ---- questions ---- */

static void open_ask(const char *title, const char *text, const char *yes, int danger, void (*fn)(const char *, void *), void *user) {
    k_strlcpy(ask.title, title, sizeof(ask.title));
    k_strlcpy(ask.text, text ? text : "", sizeof(ask.text));
    k_strlcpy(ask.yes, yes, sizeof(ask.yes));
    ask.danger = danger;
    ask.fn = fn, ask.user = user;
    ask.open = ask.fresh = 1;
    ask.has_text = 0;
    ui_focus(0);
    ui_redraw();
}

void ui_ask(const char *title, const char *text, const char *yes, int danger, void (*fn)(const char *, void *), void *user) {
    open_ask(title, text, yes, danger, fn, user);
}

void ui_ask_text(const char *title, const char *yes, const char *value, void (*fn)(const char *, void *), void *user) {
    open_ask(title, NULL, yes, 0, fn, user);
    k_strlcpy(ask.value, value ? value : "", sizeof(ask.value));
    ask.has_text = 1;
    ui_focus(ui_id("ask.text", 0));
}

static void ask_draw(void) {
    float w = K_MIN(440, ui.w - 32), tw = w - 48;
    float title = ui_text_measure(tw, ask.title, FONT_HEADING, 3), text = *ask.text ? ui_text_measure(tw, ask.text, FONT_BODY, 0) + 10 : 0;
    float h = 22 + title + text + (ask.has_text ? 52 : 0) + 20 + 36 + 20;
    R box = r_center(r_make(0, 0, ui.w, ui.h), w, h), in = r_inset(box, 24, 22);
    int go = 0, stop = 0;
    ui_fill(r_make(0, 0, ui.w, ui.h), ui_alpha(0xFF000000, 0.4f), 0);
    ui_shadow(box, 14, 26, 0.5f);
    ui_fill(box, theme.surface, 14);
    if (ui.pressed) ui.hot = ui_id("ask", 0);
    ui_text_wrap(r_top(&in, title), ask.title, FONT_HEADING, theme.text, 3);
    if (text > 0) {
        r_top(&in, 10);
        ui_text_wrap(r_top(&in, text - 10), ask.text, FONT_BODY, theme.muted, 0);
    }
    u32 field = ui_id("ask.text", 0);
    if (ask.has_text) {
        r_top(&in, 14);
        if (!ask.fresh && ui.focus == field && ui_key(VK_RETURN, 0)) go = 1;
        ui_text_field(field, r_top(&in, 38), ask.value, sizeof(ask.value), "", NULL);
    }
    r_top(&in, 20);
    R row = r_top(&in, 36);
    int ready = !ask.has_text || ask.value[strspn(ask.value, " ")];
    float yw = ui_button_width(ask.yes);
    R b = r_right(&row, yw);
    if (ask.danger) {
        float over;
        u32 id = ui_id("ask.yes", 1);
        ui_tab_stop(id);
        if (ui_click(id, b, &over)) go = 1;
        ui_fill(b, ui_mix(theme.danger, theme.text, over * 0.15f + (ui.focus == id ? 0.15f : 0)), 9);
        ui_text(b, ask.yes, FONT_STRONG, theme.on_danger, UI_CENTER);
    } else if (ui_button(ui_id("ask.yes", 0), b, ask.yes, BTN_PRIMARY, ready)) {
        go = 1;
    }
    r_right(&row, 8);
    if (ui_button(ui_id("ask.no", 0), r_right(&row, ui_button_width(T(CANCEL))), T(CANCEL), BTN_QUIET, 1)) stop = 1;
    if (!ask.fresh && ui_key(VK_ESCAPE, 0)) stop = 1;
    if (!ask.fresh && !ask.danger && ui_key(VK_RETURN, 0)) go = 1;
    ask.fresh = 0;
    go = go && ready;
    if (!go && !stop) return;
    ask.open = 0;
    ui_focus(0);
    ui_redraw();
    if (go) {
        char *s = ask.value + strspn(ask.value, " ");
        for (size_t n = strlen(s); n && s[n - 1] == ' ';) s[--n] = 0;
        ask.fn(ask.has_text ? s : NULL, ask.user);
    }
}

void menus_draw(void) {
    if (ask.open) ask_draw();
    else if (menu.n) menu_draw();
}

/* ---- of whatever is being written ---- */

static void edit_chosen(int key, void *user) {
    (void)user;
    ui_send_key(key, 1);
}

void edit_menu(int chosen) {
    UiMenuItem v[4];
    int n = 0;
    memset(v, 0, sizeof(v));
    if (chosen) v[n].icon = ICON_CUT, v[n].label = T(CUT), v[n].keys = "Ctrl+X", v[n++].id = 'X';
    if (chosen) v[n].icon = ICON_COPY, v[n].label = T(COPY), v[n].keys = "Ctrl+C", v[n++].id = 'C';
    v[n].icon = ICON_PASTE, v[n].label = T(PASTE), v[n].keys = "Ctrl+V", v[n++].id = 'V';
    v[n].icon = ICON_SELECT, v[n].label = T(SELECT_ALL), v[n].keys = "Ctrl+A", v[n++].id = 'A';
    ui_menu(ui.mx, ui.my, v, n, edit_chosen, NULL);
}
