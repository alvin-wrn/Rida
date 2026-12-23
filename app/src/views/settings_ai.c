/* Settings: reading in the company of an agent. */
#include "ai/ai.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/settings_parts.h"

static float line(R r, float y, const char *icon, const char *text) {
    float h = ui_text_wrap(r_make(r.x + 34, y, r.w - 34, 0), text, FONT_BODY, theme.text, 0);
    ui_icon(r_make(r.x, y - 1, 22, 22), icon, 18, theme.accent);
    return y + h + 10;
}

static float copy(R r, float y, const char *name, const char *label, const char *hint, int json) {
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), hint, FONT_SMALL, theme.muted, 0) + 8;
    if (ui_button(ui_id(name, 0), r_make(r.x, y, ui_button_width(label), 36), label, BTN_NORMAL, 1)) {
        KBuf b = {0};
        ai_connection(&b, json);
        clipboard_set(k_buf_cstr(&b));
        k_buf_free(&b);
        ui_toast(T(COPIED));
    }
    return y + 54;
}

float settings_ai(R r, float y) {
    char s[200];
    int on = ai_on(), busy;
    y = settings_heading(r, y, T(AI_MODE), T(AI_HINT));
    R row = r_make(r.x, y, r.w, 34), t = row;
    if (ui_toggle(ui_id("ai.on", 0), r_right(&t, 48), &on)) ai_set(on);
    ui_text(t, T(AI_SHARE), FONT_STRONG, theme.text, UI_LEFT);
    y += 34;
    const char *who = ai_guest(&busy);
    ui_text(r_make(r.x, y, r.w, 22), !on ? T(AI_IS_OFF) : who ? tr_fill(s, sizeof(s), T(AI_WITH), who, NULL) : T(AI_WAITING), FONT_SMALL, on ? theme.accent : theme.muted, UI_LEFT);
    y = settings_heading(r, y + 50, T(AI_SEES), NULL);
    y = line(r, y, ICON_BOOK, T(AI_SEES_PAGE));
    y = line(r, y, ICON_POINTER, T(AI_SEES_POINTER));
    y = line(r, y, ICON_LIBRARY, T(AI_SEES_LIBRARY));
    y = line(r, y, ICON_INFO, T(AI_CANNOT));
    y = settings_heading(r, y + 24, T(AI_PRIVACY), NULL);
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), T(AI_PRIVACY_TEXT), FONT_BODY, theme.text, 0);
    y = settings_heading(r, y + 34, T(AI_CONNECT), T(AI_CONNECT_HINT));
    y = copy(r, y, "ai.copy.command", T(AI_COPY_COMMAND), T(AI_COMMAND_HINT), 0);
    return copy(r, y, "ai.copy.json", T(AI_COPY_JSON), T(AI_JSON_HINT), 1);
}
