/* Side panel: contents, bookmarks, highlights, and one tab per extension view. */
#include "addons/extensions.h"
#include "ai/ai.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"

#include <stdio.h>

/* "page 12", or how far into the book when it has no fixed pages */
static void place_name(int page, float offset, char *out, size_t size) {
    char n[16];
    if (rd.reflow) {
        double y = reader_locate(page, offset * rd.pages[K_CLAMP(page, 0, rd.n - 1)].h);
        snprintf(out, size, "%d%%", (int)(y * 100 / K_MAX(rd.total, 1) + 0.5));
    } else {
        snprintf(n, sizeof(n), "%d", page + 1);
        tr_fill(out, size, T(PAGE_N), n, NULL);
    }
}

static void nothing(R r, const char *title, const char *hint) {
    R c = r_inset(r, 20, 16);
    ui_text(r_top(&c, 26), title, FONT_STRONG, theme.text, UI_LEFT);
    ui_text_wrap(c, hint, FONT_BODY, theme.muted, 0);
}

static void bookmarks(R r) {
    u32 id = ui_id("panel.marks", 0);
    int remove = -1;
    char s[48];
    if (!rd.book->nmarks) {
        nothing(r, T(BOOKMARKS_NONE), T(BOOKMARKS_HINT));
        return;
    }
    ui_scroll_begin(id, r, &rd.panel_scroll);
    for (int i = 0; i < rd.book->nmarks; i++) {
        const Bookmark *m = &rd.book->marks[i];
        R row = r_make(r.x + 8, r.y + 4 + (float)i * 58 - rd.panel_scroll.y, r.w - 24, 54), bin = r_make(row.x + row.w - 38, row.y + 10, 34, 34);
        float h;
        if (!ui_visible(row)) continue;
        int over = r_has(row, ui.mx, ui.my);
        if (!r_has(bin, ui.mx, ui.my) && ui_click(ui_id("panel.mark", i), row, NULL)) reader_jump(m->page, m->offset * rd.pages[K_CLAMP(m->page, 0, rd.n - 1)].h);
        h = ui_anim(ui_id("panel.mark.over", i), over ? 1.0f : 0.0f, 22);
        ui_fill(row, ui_alpha(theme.hover, h), 9);
        R in = r_inset(row, 12, 6);
        if (over && ui_icon_button(ui_id("panel.mark.x", i), bin, ICON_TRASH, T(REMOVE), 0)) remove = i;
        in.w -= over ? 30 : 0;
        place_name(m->page, m->offset, s, sizeof(s));
        ui_text(r_top(&in, 22), m->label && *m->label ? m->label : s, FONT_BODY, theme.text, UI_LEFT);
        ui_text(in, s, FONT_SMALL, theme.accent, UI_LEFT);
    }
    ui_scroll_end(id, r, &rd.panel_scroll, (float)rd.book->nmarks * 58 + 80);
    if (remove >= 0) reader_bookmark_remove(remove);
}

/* All of them as Markdown, to take them anywhere. */
static void export_highlights(void) {
    KBuf b = {0};
    char s[48];
    k_buf_fmt(&b, "# %s\n", rd.title);
    for (int i = 0; i < rd.book->nhighlights; i++) {
        const Highlight *h = &rd.book->highlights[i];
        place_name(h->page_a, 0, s, sizeof(s));
        k_buf_str(&b, "\n> ");
        for (const char *p = h->text ? h->text : ""; *p; p++)
            if (*p != '\r') k_buf_byte(&b, *p == '\n' ? ' ' : (u8)*p);
        k_buf_str(&b, "\n");
        if (h->note) k_buf_fmt(&b, "\n%s\n", h->note);
        k_buf_fmt(&b, "\n(%s)\n", s);
    }
    char *t = k_buf_cstr(&b);
    clipboard_set(t);
    k_free(t);
    ui_toast(T(COPIED));
}

static void highlights(R r) {
    u32 id = ui_id("panel.highlights", 0);
    int remove = -1;
    char s[48];
    if (!rd.book->nhighlights) {
        nothing(r, T(HIGHLIGHTS_NONE), T(HIGHLIGHTS_HINT));
        return;
    }
    R top = r_inset(r_top(&r, 46), 16, 5);
    if (ui_button(ui_id("panel.export", 0), r_left(&top, ui_button_width(T(COPY_ALL))), T(COPY_ALL), BTN_NORMAL, 1)) export_highlights();
    ui_scroll_begin(id, r, &rd.panel_scroll);
    float y = r.y + 4 - rd.panel_scroll.y, start = y;
    for (int i = 0; i < rd.book->nhighlights; i++) {
        const Highlight *h = &rd.book->highlights[i];
        const char *text = h->text ? h->text : "";
        float w = r.w - 24 - 34, th = ui_text_measure(w, text, FONT_BODY, 4), nh = h->note ? ui_text_measure(w, h->note, FONT_SMALL, 3) + 4 : 0;
        R row = r_make(r.x + 8, y, r.w - 24, th + nh + 34), bin = r_make(row.x + row.w - 36, row.y + row.h - 34, 32, 32);
        y += row.h + 6;
        if (!ui_visible(row)) continue;
        int over = r_has(row, ui.mx, ui.my);
        if (!r_has(bin, ui.mx, ui.my) && ui_click(ui_id("panel.hl", i), row, NULL)) {
            const PageText *t = pagetext_get(rd.doc, h->page_a);
            float to = 0;
            if (t && t->n) to = t->runs[pagetext_at(t, h->a, 0).run].y;
            else if (h->page_a < rd.n) { /* not loaded: ask for it now, it is one page */
                PageText *own = pagetext_load(rd.doc, h->page_a, 0);
                if (own->n) to = own->runs[pagetext_at(own, h->a, 0).run].y;
                pagetext_free(own);
            }
            reader_jump(h->page_a, 0);
            reader_go_centered(h->page_a, to);
            rd.editing = i;
        }
        ui_fill(row, i == rd.editing ? theme.accent_soft : ui_alpha(theme.hover, ui_anim(ui_id("panel.hl.over", i), over ? 1.0f : 0.0f, 22)), 9);
        ui_fill(r_make(row.x + 8, row.y + 10, 4, row.h - 20), highlight_colors[h->color & 3], 2);
        ui_text_wrap(r_make(row.x + 22, row.y + 8, w, 0), text, FONT_BODY, theme.text, 4);
        if (h->note) ui_text_wrap(r_make(row.x + 22, row.y + 12 + th, w, 0), h->note, FONT_SMALL, theme.muted, 3);
        place_name(h->page_a, 0, s, sizeof(s));
        ui_text(r_make(row.x + 22, row.y + row.h - 26, w, 20), s, FONT_SMALL, theme.accent, UI_LEFT);
        if (over && ui_icon_button(ui_id("panel.hl.x", i), bin, ICON_TRASH, T(REMOVE), 0)) remove = i;
    }
    ui_scroll_end(id, r, &rd.panel_scroll, y - start + 80);
    if (remove >= 0) reader_highlight_remove(remove);
}

void reader_panel_draw(R r) {
    ExtView v[8];
    int n = extension_views(RIDA_VIEW_SIDEBAR, v, 8), shown = -1;
    static const char *const icons[4] = {ICON_CONTENTS, ICON_BOOKMARK, ICON_HIGHLIGHT, ICON_COMPANION};
    const char *names[4] = {T(CONTENTS), T(BOOKMARKS), T(HIGHLIGHTS), T(AI_TALKS)};
    int own = ai_level() == AI_PART || talk_count() ? 4 : 3;
    if (rd.tab == PANEL_TALKS && own < 4) rd.tab = PANEL_CONTENTS;
    ui_ground(r, theme.surface);
    for (int i = 0; i < n && rd.tab == PANEL_EXTENSION; i++)
        if (!strcmp(v[i].key, rd.panel)) shown = i;
    if (rd.tab == PANEL_EXTENSION && shown < 0) rd.tab = PANEL_CONTENTS; /* it was removed */
    R tabs = r_inset(r_top(&r, 52), 10, 8);
    PanelTab before = rd.tab;
    for (int i = 0; i < own; i++) {
        if (ui_icon_button(ui_id("panel.tab", i), r_left(&tabs, 36), icons[i], names[i], (int)rd.tab == i)) rd.tab = (PanelTab)i;
        r_left(&tabs, 4);
    }
    for (int i = 0; i < n; i++) {
        if (ui_icon_button(ui_id("panel.ext", i), r_left(&tabs, 36), v[i].icon ? v[i].icon : ICON_EXTENSION, v[i].title, i == shown)) {
            rd.tab = PANEL_EXTENSION;
            k_strlcpy(rd.panel, v[i].key, sizeof(rd.panel));
        }
        r_left(&tabs, 4);
    }
    if (before != rd.tab) rd.panel_scroll.y = rd.panel_scroll.target = 0;
    if (shown >= 0 && before == PANEL_EXTENSION) extension_view_draw(v[shown], r);
    else if (rd.tab == PANEL_MARKS) bookmarks(r);
    else if (rd.tab == PANEL_HIGHLIGHTS) highlights(r);
    else if (rd.tab == PANEL_TALKS) reader_talks_draw(r);
    else reader_contents_draw(r);
}
