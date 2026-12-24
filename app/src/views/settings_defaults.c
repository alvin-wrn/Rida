/* Settings: opening documents with this program by default. */
#include "core/i18n.h"
#include "platform/defaults.h"
#include "ui/icon.h"
#include "views/settings_parts.h"

float settings_defaults(R r, float y) {
    const DefaultRow *v;
    int n = defaults_rows(&v);
    y = settings_heading(r, y, T(DEFAULTS), T(DEFAULTS_HINT));
    for (int i = 0; i < n; i++) {
        R c = r_make(r.x, y, r.w, 38), in = r_inset(c, 14, 0);
        ui_fill(c, v[i].ours ? theme.accent_soft : theme.surface, 10);
        ui_icon(r_left(&in, 26), v[i].ours ? ICON_CHECK : ICON_FILE, 18, v[i].ours ? theme.accent : theme.muted);
        r_left(&in, 8);
        const char *by = v[i].ours ? "R\xC4\xAB" "d\xC4\x81" : v[i].program[0] ? v[i].program : T(DEFAULTS_NONE);
        ui_text(r_right(&in, in.w * 0.4f), by, FONT_BODY, v[i].ours ? theme.accent : theme.muted, UI_RIGHT);
        r_right(&in, 10);
        ui_text(r_left(&in, K_MIN(ui_text_width(v[i].name, FONT_STRONG) + 12, in.w)), v[i].name, FONT_STRONG, theme.text, UI_LEFT);
        ui_text(in, v[i].extensions, FONT_SMALL, theme.muted, UI_LEFT);
        y += 42;
    }
    y += 6;
    float w = ui_button_width(T(DEFAULTS_CHOOSE));
    R b = r_make(r.x, y, w, 36);
    if (defaults_busy()) ui_spinner(b, theme.accent);
    else if (ui_button(ui_id("set.defaults", 0), b, T(DEFAULTS_CHOOSE), BTN_NORMAL, n > 0)) defaults_choose();
    if (defaults_registered() && ui_button(ui_id("set.defaults.forget", 0), r_make(r.x + w + 8, y, ui_button_width(T(DEFAULTS_FORGET)), 36), T(DEFAULTS_FORGET), BTN_QUIET, !defaults_busy())) defaults_forget();
    return y + 56;
}
