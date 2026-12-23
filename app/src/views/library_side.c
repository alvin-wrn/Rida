/* The sections of the library, the collections and the trash. */
#include "core/i18n.h"
#include "library/bin.h"
#include "library/collections.h"
#include "ui/icon.h"
#include "views/library_parts.h"

#include <stdio.h>

static UiScroll scroll;

static void entry(R *c, int s, const char *icon, int compact, float right) {
    int on = s == lib.section, n = s == SHELVES ? 0 : shelf_count(s);
    float h;
    const char *name = library_section_name(s);
    R row = r_make(c->x, c->y, c->w, 38);
    u32 id = ui_id("lib.section", s);
    c->y += 41;
    if (ui_click(id, row, &h) && !on) library_go(s);
    if (ui.hot == id && ui.right_pressed) {
        if (s >= SHELF_COLLECTION) library_collection_menu(s - SHELF_COLLECTION);
        else if (s == SHELF_TRASH) library_trash_menu();
    }
    ui_fill(row, on ? theme.accent_soft : ui_alpha(theme.hover, h), 10);
    u32 fg = on ? theme.accent : ui_mix(theme.muted, theme.text, h);
    ui_icon(r_left(&row, compact ? row.w : 40), icon, 19, fg);
    if (compact) {
        if (ui.hot == id) ui_tooltip(r_make(right, row.y, 10, 24), name);
        return;
    }
    char count[16];
    snprintf(count, sizeof(count), "%d", n);
    if (n) ui_text(r_right(&row, 46), count, FONT_SMALL, theme.muted, UI_CENTER);
    ui_text(row, name, FONT_BODY, fg, UI_LEFT);
}

void library_side_draw(R r) {
    static const int order[SHELVES] = {SHELF_ALL, SHELF_READING, SHELF_FAVORITES, SHELF_MOST_READ, SHELF_NEW, SHELF_UNREAD, SHELF_FORGOTTEN, SHELF_FINISHED};
    static const char *const icons[SHELVES] = {ICON_LIBRARY, ICON_BOOK, ICON_STAR, ICON_FLAME, ICON_NEW, ICON_FILE, ICON_HOURGLASS, ICON_DONE};
    int compact = r.w < 100;
    u32 id = ui_id("lib.side", 0);
    ui_ground(r, theme.surface);
    ui_scroll_begin(id, r, &scroll);
    float start = r.y + 14 - scroll.y;
    R c = r_make(r.x + 10, start, r.w - 20, r.h);
    for (int i = 0; i < SHELVES; i++) entry(&c, order[i], icons[i], compact, r.x + r.w);
    c.y += 12;
    R head = r_make(c.x, c.y, c.w, 32), add = compact ? r_center(head, 34, 32) : r_right(&head, 34);
    if (!compact) ui_text(r_inset(head, 11, 0), T(COLLECTIONS), FONT_SMALL, theme.muted, UI_LEFT);
    if (ui_icon_button(ui_id("lib.collection.new", 0), add, ICON_COLLECTION_ADD, T(COLLECTION_NEW), 0)) library_new_collection();
    c.y += 36;
    for (int i = 0; i < collections_count(); i++) entry(&c, SHELF_COLLECTION + collections_at(i)->id, ICON_COLLECTION, compact, r.x + r.w);
    c.y += 12;
    entry(&c, SHELVES, ICON_CHART, compact, r.x + r.w);
    if (trash_count() || delete_way() == DELETE_TRASH || lib.section == SHELF_TRASH) entry(&c, SHELF_TRASH, ICON_TRASH, compact, r.x + r.w);
    ui_scroll_end(id, r, &scroll, c.y - start + 24);
}
