/* Settings: reading in the company of an agent. */
#include "ai/ai.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/agent_state.h"
#include "views/settings_parts.h"

static float line(R r, float y, const char *icon, const char *text) {
    float h = ui_text_wrap(r_make(r.x + 34, y, r.w - 34, 0), text, FONT_BODY, theme.text, 0);
    ui_icon(r_make(r.x, y - 1, 22, 22), icon, 18, theme.accent);
    return y + h + 10;
}

static float copy(R r, float y, const char *name, const char *label, const char *hint, AiConnection how) {
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), hint, FONT_SMALL, theme.muted, 0) + 8;
    if (ui_button(ui_id(name, 0), r_make(r.x, y, ui_button_width(label), 36), label, BTN_NORMAL, 1)) {
        KBuf b = {0};
        ai_connection(&b, how);
        clipboard_set(k_buf_cstr(&b));
        k_buf_free(&b);
        ui_toast(T(COPIED));
    }
    return y + 54;
}

static float allow(R r, float y, const char *key, const char *label, const char *hint) {
    int on = setting_num(key, 1) != 0;
    R row = r_make(r.x, y, r.w, 34);
    if (ui_toggle(ui_id(key, 0), r_right(&row, 48), &on)) setting_set_num(key, on);
    ui_text(row, label, FONT_BODY, theme.text, UI_LEFT);
    return y + 32 + ui_text_wrap(r_make(r.x, y + 32, r.w - 60, 0), hint, FONT_SMALL, theme.muted, 0) + 12;
}

static void renew(const char *none, void *user) {
    (void)none, (void)user;
    ai_new_password();
    ui_toast(T(AI_RENEWED));
}

/* What to paste to the agent: with it, nothing has to be explained. */
static float prompt(R r, float y) {
    char address[60];
    KBuf b = {0};
    ai_address(address, sizeof(address));
    y = settings_heading(r, y, T(AI_PROMPT), T(AI_PROMPT_HINT));
    if (!*address) return y + ui_text_wrap(r_make(r.x, y, r.w, 0), T(AI_NO_PORT), FONT_BODY, theme.text, 0);
    ai_prompt(&b);
    const char *s = k_buf_cstr(&b);
    float h = ui_text_measure(r.w - 32, s, FONT_SMALL, 0) + 28;
    ui_fill(r_make(r.x, y, r.w, h), theme.raised, 11);
    ui_text_wrap(r_make(r.x + 16, y + 14, r.w - 32, 0), s, FONT_SMALL, theme.text, 0);
    y += h + 12;
    R row = r_make(r.x, y, r.w, 36);
    if (ui_button(ui_id("ai.prompt", 0), r_left(&row, ui_button_width(T(AI_COPY_PROMPT))), T(AI_COPY_PROMPT), BTN_PRIMARY, 1)) clipboard_set(s), ui_toast(T(COPIED));
    r_left(&row, 8);
    if (ui_button(ui_id("ai.renew", 0), r_left(&row, ui_button_width(T(AI_RENEW))), T(AI_RENEW), BTN_NORMAL, 1)) ui_ask(T(AI_RENEW), T(AI_RENEW_TEXT), T(AI_RENEW), 0, renew, NULL);
    k_buf_free(&b);
    return y + 46 + ui_text_wrap(r_make(r.x, y + 46, r.w, 0), T(AGENT_CANNOT_CONNECT), FONT_SMALL, theme.muted, 0);
}

float settings_ai(R r, float y) {
    char s[200];
    int busy, level = ai_level();
    const char *names[3] = {T(AI_LEVEL_OFF), T(AI_LEVEL_LOOK), T(AI_LEVEL_PART)}, *who = ai_guest(&busy);
    y = settings_heading(r, y, T(AI_MODE), T(AI_HINT));
    if (ui_segments(ui_id("ai.level", 0), r_make(r.x, y, K_MIN(r.w, 460), 36), names, 3, &level)) ai_set((AiLevel)level);
    y += 46;
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), level == AI_OFF ? T(AI_IS_OFF) : level == AI_LOOK ? T(AI_LOOK_TEXT) : T(AI_PART_TEXT), FONT_BODY, theme.text, 0) + 4;
    if (level) ui_text(r_make(r.x, y, r.w, 22), who ? tr_fill(s, sizeof(s), T(AI_WITH), who, NULL) : T(AI_WAITING), FONT_SMALL, theme.accent, UI_LEFT), y += 22;
    if (level == AI_PART && who) agent_presence(r_make(r.x, y, r.w, 22)), y += 22;
    if (level) y = prompt(r, y + 24);
    if (level == AI_PART) {
        y = settings_heading(r, y + 34, T(AI_ALLOW), NULL);
        y = allow(r, y, "ai.first", T(AI_FIRST), T(AI_FIRST_HINT));
        y = allow(r, y, "ai.turn", T(AI_TURN), T(AI_TURN_HINT));
        y = allow(r, y, "ai.voice", T(AI_VOICE), T(AI_VOICE_HINT));
    }
    y = settings_heading(r, y + 30, T(AI_SEES), NULL);
    y = line(r, y, ICON_BOOK, T(AI_SEES_PAGE));
    y = line(r, y, ICON_POINTER, T(AI_SEES_POINTER));
    y = allow(r, y + 6, "ai.notes", T(AI_NOTES), T(AI_NOTES_HINT));
    y = allow(r, y, "ai.library", T(AI_LIBRARY), T(AI_SEES_LIBRARY));
    y = line(r, y + 4, ICON_INFO, T(AI_CANNOT));
    y = settings_heading(r, y + 24, T(AI_PRIVACY), NULL);
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), T(AI_PRIVACY_TEXT), FONT_BODY, theme.text, 0);
    y = settings_heading(r, y + 34, T(AI_CONNECT), T(AI_CONNECT_HINT));
    y = copy(r, y, "ai.copy.command", T(AI_COPY_COMMAND), T(AI_COMMAND_HINT), CONNECT_COMMAND);
    y = copy(r, y, "ai.copy.toml", T(COPY_FOR_CHATGPT), T(FOR_CHATGPT_HINT), CONNECT_TOML);
    return copy(r, y, "ai.copy.json", T(AI_COPY_JSON), T(AI_JSON_HINT), CONNECT_JSON);
}
