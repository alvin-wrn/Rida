/* Side panel: the conversations with an agent, and what it has marked. */
#include "ai/ai.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/agent_state.h"
#include "views/reader_talk.h"
#include "views/views.h"

#include <stdio.h>

const char *reader_talk_flat(const char *s, char *out, size_t size) {
    k_strlcpy(out, s, size);
    for (char *p = out; *p; p++)
        if ((u8)*p < 32) *p = ' ';
    return out;
}

static void write_one(const Talk *t, KBuf *b) {
    if (t->quote) {
        k_buf_str(b, "\n> ");
        for (const char *p = t->quote; *p; p++)
            if (*p != '\r') k_buf_byte(b, *p == '\n' ? ' ' : (u8)*p);
        k_buf_str(b, "\n");
    }
    for (int i = 0; i < t->n; i++) k_buf_fmt(b, "\n**%s:** %s\n", t->v[i].who ? t->v[i].who : T(AI_YOU), t->v[i].text);
    if (!rd.reflow) k_buf_fmt(b, "\n(%d)\n", t->page_a + 1);
}

void reader_talk_copy(const Talk *t) {
    KBuf b = {0};
    if (!t) k_buf_fmt(&b, "# %s\n", rd.title);
    if (t) write_one(t, &b);
    for (int i = 0; !t && i < talk_count(); i++) write_one(talk_at(i), &b);
    clipboard_set(k_buf_cstr(&b));
    k_buf_free(&b);
    ui_toast(T(COPIED));
}

static void clear(const char *none, void *user) {
    (void)none, (void)user;
    talk_remove_marks_of_agents();
}

static float row(R r, float y, int i) {
    const Talk *t = talk_at(i);
    const TalkMessage *m = t->n ? &t->v[t->n - 1] : NULL;
    char s[60], flat[400], *said = m ? markdown_flat(m->text) : NULL;
    for (char *p = said; p && *p; p++)
        if ((u8)*p < 32) *p = ' ';
    const char *title = t->quote ? reader_talk_flat(t->quote, flat, sizeof(flat)) : t->kind == TALK_REGION ? T(AI_REGION) : T(AI_PAGE), *who = m ? m->who ? m->who : T(AI_YOU) : t->who;
    float w = r.w - 24 - 34, th = ui_text_measure(w, title, FONT_SMALL, 2), mh = m ? ui_text_measure(w, said, FONT_BODY, 3) + 4 : 0, over;
    R b = r_make(r.x + 8, y, r.w - 24, th + mh + 38);
    if (!ui_visible(b)) {
        k_free(said);
        return b.h + 6;
    }
    if (ui_click(ui_id("talks.row", t->id), b, &over)) reader_talk_go(t->id);
    ui_fill(b, ui_alpha(theme.hover, over), 9);
    ui_fill(r_make(b.x + 8, b.y + 10, 4, b.h - 20), talk_colors[t->color], 2);
    ui_text_wrap(r_make(b.x + 22, b.y + 8, w, 0), title, FONT_SMALL, theme.muted, 2);
    if (m) ui_text_wrap(r_make(b.x + 22, b.y + 10 + th, w, 0), said, FONT_BODY, theme.text, 3);
    k_free(said);
    if (rd.reflow) snprintf(s, sizeof(s), "%.50s", who ? who : "");
    else snprintf(s, sizeof(s), "%.40s, %d", who ? who : "", t->page_a + 1);
    ui_text(r_make(b.x + 22, b.y + b.h - 26, w, 20), s, FONT_SMALL, theme.accent, UI_LEFT);
    if (agent_thinks(t) && !reader_talk_is_open(t->id)) agent_dots(r_make(b.x + b.w - 40, b.y + b.h - 27, 30, 20), 5, theme.accent);
    if (t->unread) ui_fill(r_make(b.x + b.w - 18, b.y + 12, 9, 9), theme.accent, 4.5f);
    return b.h + 6;
}

void reader_talks_draw(R r) {
    u32 id = ui_id("talks.list", 0);
    int n = talk_count();
    R top = r_inset(r_top(&r, 46), 16, 5);
    if (ui_button(ui_id("talks.ask", 0), r_left(&top, ui_button_width(T(AI_ASK))), T(AI_ASK), BTN_PRIMARY, reader_can_ask())) reader_ask_page();
    if (n && ui_icon_button(ui_id("talks.clear", 0), r_right(&top, 36), ICON_TRASH, T(AI_CLEAR), 0)) ui_ask(T(AI_CLEAR), T(AI_CLEAR_TEXT), T(REMOVE), 1, clear, NULL);
    if (n && ui_icon_button(ui_id("talks.copy", 0), r_right(&top, 36), ICON_COPY, T(COPY_ALL), 0)) reader_talk_copy(NULL);
    agent_presence(r_inset(r_top(&r, 30), 18, 4));
    if (!n) {
        R c = r_inset(r, 20, 16);
        ui_text(r_top(&c, 26), T(AI_TALKS_NONE), FONT_STRONG, theme.text, UI_LEFT);
        ui_text_wrap(c, T(AI_TALKS_HINT), FONT_BODY, theme.muted, 0);
        return;
    }
    ui_scroll_begin(id, r, &rd.panel_scroll);
    float y = r.y + 4 - rd.panel_scroll.y, start = y;
    for (int i = 0; i < n; i++) y += row(r, y, i);
    ui_scroll_end(id, r, &rd.panel_scroll, y - start + 80);
}
