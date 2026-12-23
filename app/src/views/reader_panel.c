/* Side panel: contents, bookmarks, highlights, and one tab per extension view. */
#include "addons/extensions.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/reader_state.h"

#include <stdio.h>

#define ROW 34.0f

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

static void contents(R r) {
    u32 id = ui_id("panel.contents", 0);
    if (!rd.noutline) {
        ui_text_wrap(r_inset(r, 20, 16), T(NO_CONTENTS), FONT_BODY, theme.muted, 0);
        return;
    }
    if (rd.outline_guessed) {
        R note = r_inset(r_top(&r, 40), 20, 0);
        ui_text_wrap(note, T(CONTENTS_GUESSED), FONT_SMALL, theme.muted, 2);
    }
    int here = -1;
    float at = rd.nrows ? rd.leaves[rd.rows[reader_row_at(rd.scroll)].first].y0 : 0;
    if (!rd.paged && rd.nrows) at = (float)((rd.scroll - rd.leaves[rd.pages[rd.page].leaf].y) / (double)rd.zoom);
    for (int i = 0; i < rd.noutline; i++) {
        const OutlineItem *o = &rd.outline[i];
        if (o->page >= 0 && (o->page < rd.page || (o->page == rd.page && o->y <= at + rd.view.h * 0.4f / rd.zoom))) here = i;
    }
    ui_scroll_begin(id, r, &rd.panel_scroll);
    int first = K_MAX((int)(rd.panel_scroll.y / ROW), 0), last = K_MIN(first + (int)(r.h / ROW) + 2, rd.noutline);
    for (int i = first; i < last; i++) {
        const OutlineItem *o = &rd.outline[i];
        R row = r_make(r.x + 8, r.y + 4 + (float)i * ROW - rd.panel_scroll.y, r.w - 24, ROW - 2);
        float h, indent = 12 + (float)K_MIN(o->level, 6) * 14;
        if (ui_click(ui_id("panel.item", i), row, &h) && o->page >= 0) reader_jump(o->page, o->y);
        ui_fill(row, i == here ? theme.accent_soft : ui_alpha(theme.hover, h), 8);
        R t = r_make(row.x + indent, row.y, row.w - indent - 8, row.h);
        if (!rd.reflow && o->page >= 0) {
            char s[16];
            snprintf(s, sizeof(s), "%d", o->page + 1);
            ui_text(r_right(&t, 34), s, FONT_SMALL, theme.muted, UI_RIGHT);
        }
        const UiFont f = o->level ? FONT_BODY : FONT_STRONG;
        ui_text(t, o->title, f, i == here ? theme.accent : o->level ? theme.muted : theme.text, UI_LEFT);
        if (h > 0.9f && ui_text_width(o->title, f) > t.w) ui_tooltip(row, o->title);
    }
    ui_scroll_end(id, r, &rd.panel_scroll, (float)rd.noutline * ROW + 80);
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
    static const char *const icons[3] = {ICON_CONTENTS, ICON_BOOKMARK, ICON_HIGHLIGHT};
    const char *names[3] = {T(CONTENTS), T(BOOKMARKS), T(HIGHLIGHTS)};
    ui_ground(r, theme.surface);
    for (int i = 0; i < n && rd.tab == PANEL_EXTENSION; i++)
        if (!strcmp(v[i].key, rd.panel)) shown = i;
    if (rd.tab == PANEL_EXTENSION && shown < 0) rd.tab = PANEL_CONTENTS; /* it was removed */
    R tabs = r_inset(r_top(&r, 52), 10, 8);
    PanelTab before = rd.tab;
    for (int i = 0; i < 3; i++) {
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
    else contents(r);
}
