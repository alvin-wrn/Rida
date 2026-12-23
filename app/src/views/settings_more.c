/* Settings: the font of the interface, what deleting does, and new versions. */
#include "addons/updates.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/bin.h"
#include "ui/icon.h"
#include "views/font_picker.h"
#include "views/settings_parts.h"

#include <stdio.h>

float settings_font(R r, float y) {
    static FontPicker picker;
    char font[80];
    int changed = 0;
    y = settings_heading(r, y, T(UI_FONT), T(UI_FONT_HINT));
    k_strlcpy(font, setting("ui.font", ""), sizeof(font));
    y = font_picker(r_make(r.x, y, K_MIN(r.w, 420), r.h), y, &picker, FONT_FOR_UI, font, sizeof(font), T(UI_FONT_USUAL), &changed);
    if (changed) {
        setting_set("ui.font", font[0] ? font : NULL);
        if (!ui_font(font) && font[0]) {
            ui_toast(T(UI_FONT_BAD));
            setting_set("ui.font", NULL);
        }
    }
    return y + 20;
}

/* One of a few, as a list of rows with what each one means. */
static int choose(R r, float *y, const char *name, const char *label, const char *hint, int on) {
    float h, th = ui_text_measure(r.w - 60, hint, FONT_SMALL, 0);
    R c = r_make(r.x, *y, r.w, 38 + th);
    int click = ui_click(ui_id(name, 0), c, &h);
    ui_fill(c, on ? theme.accent_soft : ui_mix(theme.surface, theme.raised, h), 12);
    R in = r_inset(c, 14, 8);
    if (on) ui_icon(r_right(&in, 28), ICON_CHECK, 20, theme.accent);
    ui_text(r_top(&in, 22), label, FONT_STRONG, theme.text, UI_LEFT);
    ui_text_wrap(in, hint, FONT_SMALL, theme.muted, 0);
    *y += c.h + 6;
    return click && !on;
}

float settings_delete(R r, float y) {
    DeleteWay way = delete_way();
    y = settings_heading(r, y, T(DELETE_SETTINGS), T(DELETE_SETTINGS_HINT));
    if (choose(r, &y, "set.delete.trash", T(DELETE_TO_TRASH), T(DELETE_TO_TRASH_HINT), way == DELETE_TRASH)) delete_way_set(DELETE_TRASH);
    if (choose(r, &y, "set.delete.windows", T(DELETE_TO_WINDOWS), T(DELETE_TO_WINDOWS_HINT), way == DELETE_WINDOWS)) delete_way_set(DELETE_WINDOWS);
    if (choose(r, &y, "set.delete.forever", T(DELETE_AT_ONCE), T(DELETE_AT_ONCE_HINT), way == DELETE_FOREVER)) delete_way_set(DELETE_FOREVER);
    if (way != DELETE_TRASH && !trash_count()) return y + 20;
    static const int days[5] = {0, 7, 30, 90, 365};
    char n[4][32];
    const char *names[5] = {T(NEVER)};
    int at = 0;
    for (int i = 1; i < 5; i++) {
        char d[8];
        snprintf(d, sizeof(d), "%d", days[i]);
        names[i] = tr_fill(n[i - 1], sizeof(n[0]), T(DAYS), d, NULL);
        if (trash_days() == days[i]) at = i;
    }
    y += 12;
    ui_text(r_make(r.x, y, r.w, 26), T(TRASH_AUTO), FONT_STRONG, theme.text, UI_LEFT);
    if (ui_segments(ui_id("set.trash.days", 0), r_make(r.x, y + 30, K_MIN(r.w, 520), 36), names, 5, &at)) trash_days_set(days[at]);
    y += 74;
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), T(TRASH_AUTO_HINT), FONT_SMALL, theme.muted, 0);
    return y + 24;
}

float settings_option(R r, float y, const char *name, const char *label, const char *hint, int on, void (*set)(int)) {
    R row = r_make(r.x, y, r.w, 30), text = row;
    if (ui_toggle(ui_id(name, 0), r_right(&text, 48), &on)) set(on);
    ui_text(text, label, FONT_BODY, theme.text, UI_LEFT);
    y += 30;
    return y + ui_text_wrap(r_make(r.x, y, r.w - 70, 0), hint, FONT_SMALL, theme.muted, 0) + 14;
}

float settings_updates(R r, float y) {
    y = settings_heading(r, y, T(UPDATES), NULL);
    y = settings_option(r, y, "set.updates.look", T(UPDATES_LOOK), T(UPDATES_LOOK_HINT), updates_look(), updates_look_set);
    if (updates_look()) y = settings_option(r, y, "set.updates.auto", T(UPDATES_AUTO), T(UPDATES_AUTO_HINT), updates_by_itself(), updates_by_itself_set);
    return updates_banner(r, y) + 10;
}

/* How many there are, and a button for all of them. Nothing if there are none. */
float updates_banner(R r, float y) {
    char s[200], n[16];
    int count = updates_count();
    if (!count && !updates_running()) return y;
    R c = r_make(r.x, y, r.w, 56), in = r_inset(c, 16, 10);
    ui_fill(c, theme.accent_soft, 13);
    ui_icon(r_left(&in, 28), ICON_DOWNLOAD, 21, theme.accent);
    r_left(&in, 10);
    if (updates_running() || catalog_busy()) {
        ui_spinner(r_right(&in, 40), theme.accent);
    } else {
        const char *label = count == 1 ? T(UPDATE) : T(UPDATE_ALL);
        if (ui_button(ui_id("updates.all", 0), r_right(&in, ui_button_width(label)), label, BTN_PRIMARY, 1)) updates_install();
        r_right(&in, 10);
    }
    snprintf(n, sizeof(n), "%d", count);
    ui_text(in, updates_running() ? T(UPDATING) : count == 1 ? T(UPDATES_FOUND_ONE) : tr_fill(s, sizeof(s), T(UPDATES_FOUND), n, NULL), FONT_STRONG, theme.text, UI_LEFT);
    return y + 66;
}
