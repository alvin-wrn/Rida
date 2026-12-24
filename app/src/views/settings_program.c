/* Settings: whether there is a newer Rīdā, and what to do then. */
#include "app_version.h"
#include "core/i18n.h"
#include "program/program.h"
#include "ui/icon.h"
#include "views/settings_parts.h"

float settings_program(R r, float y) {
    char s[200], h[200];
    const char *v = program_version(), *text, *hint = tr_fill(h, sizeof(h), T(PROGRAM_PRESENT), APP_VERSION, NULL), *label = NULL;
    void (*fn)(void) = NULL;
    int busy = 0, news = 0, style = BTN_PRIMARY;
    switch (program_state()) {
    case PROGRAM_LOOKING: text = T(PROGRAM_LOOKING_TEXT), busy = 1; break;
    case PROGRAM_GETTING: text = tr_fill(s, sizeof(s), T(PROGRAM_GETTING_TEXT), v, NULL), busy = 1; break;
    case PROGRAM_FOUND: text = tr_fill(s, sizeof(s), T(PROGRAM_FOUND_TEXT), v, NULL), label = T(UPDATE), fn = program_get, news = 1; break;
    case PROGRAM_FAILED: text = tr_fill(s, sizeof(s), T(PROGRAM_FAILED_TEXT), v, NULL), label = T(RETRY), fn = program_get; break;
    case PROGRAM_CLOSED: text = tr_fill(s, sizeof(s), T(PROGRAM_FOUND_TEXT), v, NULL), hint = T(PROGRAM_CLOSED_HINT), label = T(PROGRAM_BY_HAND), fn = program_news; break;
    case PROGRAM_READY: text = tr_fill(s, sizeof(s), T(PROGRAM_READY_TEXT), v, NULL), hint = T(PROGRAM_READY_HINT), label = T(PROGRAM_RESTART), fn = program_restart, news = 1; break;
    case PROGRAM_NO_ANSWER: text = T(PROGRAM_NO_ANSWER_TEXT), label = T(RETRY), fn = program_look, style = BTN_NORMAL; break;
    case PROGRAM_LATEST: text = T(PROGRAM_LATEST_TEXT), label = T(PROGRAM_LOOK_NOW), fn = program_look, news = 1, style = BTN_NORMAL; break;
    default: text = tr_fill(s, sizeof(s), T(PROGRAM_PRESENT), APP_VERSION, NULL), hint = "", label = T(PROGRAM_LOOK_NOW), fn = program_look, news = 1, style = BTN_NORMAL;
    }
    y = settings_heading(r, y, T(UPDATES), NULL);
    float bw = label ? ui_button_width(label) : 40, nw = news ? ui_button_width(T(PROGRAM_NEWS)) + 6 : 0, tw = r.w - 32 - 38 - bw - nw - 10;
    float th = *hint ? ui_text_measure(tw, hint, FONT_SMALL, 0) : 0;
    R c = r_make(r.x, y, r.w, K_MAX(24 + 22 + th, 56)), in = r_inset(c, 16, 10);
    ui_fill(c, program_waiting() ? theme.accent_soft : theme.surface, 13);
    ui_icon(r_left(&in, 28), program_state() == PROGRAM_LATEST ? ICON_CHECK : ICON_DOWNLOAD, 21, theme.accent);
    r_left(&in, 10);
    R b = r_center(r_right(&in, bw), bw, 36);
    if (busy) ui_spinner(b, theme.accent);
    else if (label && ui_button(ui_id("program.do", 0), b, label, style, 1)) fn();
    if (news && ui_button(ui_id("program.news", 0), r_center(r_right(&in, nw), nw - 6, 36), T(PROGRAM_NEWS), BTN_QUIET, 1)) program_news();
    r_right(&in, 10);
    in = r_center(in, in.w, 22 + th);
    ui_text(r_top(&in, 22), text, FONT_STRONG, theme.text, UI_LEFT);
    if (*hint) ui_text_wrap(in, hint, FONT_SMALL, theme.muted, 0);
    y += c.h + 20;
    y = settings_option(r, y, "set.program.look", T(PROGRAM_LOOK), T(PROGRAM_LOOK_HINT), program_look_on(), program_look_set);
    if (program_look_on()) y = settings_option(r, y, "set.program.auto", T(PROGRAM_AUTO), T(PROGRAM_AUTO_HINT), program_by_itself(), program_by_itself_set);
    return y + 10;
}
