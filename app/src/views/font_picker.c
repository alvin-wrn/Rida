#include "views/font_picker.h"

#include "core/i18n.h"
#include "library/shelf.h"
#include "ui/icon.h"
#include "views/views.h"

float font_picker(R r, float y, FontPicker *p, FontUse use, char *value, size_t size, const char *usual, int *changed) {
    float h;
    int k = (int)use;
    R box = r_make(r.x, y, r.w, 36);
    if (ui_click(ui_id("font", k), box, &h)) p->open = !p->open;
    ui_fill(box, ui_mix(theme.hover, theme.active, h), 9);
    R in = r_inset(box, 12, 0);
    ui_icon(r_right(&in, 20), p->open ? ICON_UP : ICON_DOWN, 16, theme.muted);
    ui_text(in, value[0] ? value : usual, FONT_BODY, theme.text, UI_LEFT);
    y += 42;
    if (!p->open) return y;
    const FontFamily *f;
    int n = fonts_list(&f);
    ui_text_field(ui_id("font.filter", k), r_make(r.x, y, r.w, 34), p->filter, sizeof(p->filter), T(FONT_SEARCH), ICON_SEARCH);
    y += 40;
    R list = r_make(r.x, y, r.w, 230);
    ui_fill(list, theme.window, 9);
    if (!n) {
        ui_spinner(list, theme.accent);
        return y + 240;
    }
    static int *shown, cap;
    int count = 0;
    if (!p->filter[0]) K_PUSH(shown, count, cap, -1);
    for (int i = 0; i < n; i++)
        if (!p->filter[0] || text_contains(f[i].name, p->filter)) K_PUSH(shown, count, cap, i);
    u32 id = ui_id("font.list", k);
    ui_scroll_begin(id, list, &p->scroll);
    for (int i = K_MAX((int)(p->scroll.y / 30), 0); i < count; i++) {
        R row = r_make(list.x + 4, list.y + 4 + (float)i * 30 - p->scroll.y, list.w - 22, 28);
        if (row.y > list.y + list.h) break;
        const char *name = shown[i] < 0 ? "" : f[shown[i]].name;
        int on = !strcmp(name, value);
        if (ui_click(ui_id("font.item", i + k * 100000), row, &h)) {
            k_strlcpy(value, name, size);
            *changed = 1;
        }
        ui_fill(row, on ? theme.accent_soft : ui_alpha(theme.hover, h), 7);
        R t = r_inset(row, 10, 0);
        if (shown[i] >= 0 && f[shown[i]].added) ui_icon(r_right(&t, 18), ICON_PLUS, 13, theme.accent);
        ui_text(t, *name ? name : usual, FONT_BODY, on ? theme.accent : theme.text, UI_LEFT);
    }
    ui_scroll_end(id, list, &p->scroll, (float)count * 30 + 8);
    y += 238;
    if (ui_button(ui_id("font.install", k), r_make(r.x, y, ui_button_width(T(FONT_INSTALL)), 34), T(FONT_INSTALL), BTN_NORMAL, 1)) {
        font_install_for(use);
        app_browse(BROWSE_FONT);
    }
    return y + 42;
}
