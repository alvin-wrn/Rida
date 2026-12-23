/* The library: the documents of a section, as covers. */
#include "views/library_parts.h"

#include "addons/addons.h"
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/bin.h"
#include "library/collections.h"
#include "library/covers.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

#define GAP 24.0f

LibraryView lib = {.section = -1, .cursor = -1, .anchor = -1};

static void restart(void) {
    lib.scroll.y = lib.scroll.target = 0;
    lib.cursor = lib.anchor = -1;
    lib.pointed = NULL;
    library_pick_none();
}

void library_go(int section) {
    lib.section = section;
    restart();
    setting_set_num("library.section", section);
    ui_redraw();
}

const char *library_section_name(int s) {
    const Collection *c = s >= SHELF_COLLECTION ? collection_find(s - SHELF_COLLECTION) : NULL;
    if (c) return c->name;
    switch (s) {
    case SHELF_ALL: return T(SHELF_ALL_NAME);
    case SHELF_READING: return T(SHELF_READING_NAME);
    case SHELF_FAVORITES: return T(SHELF_FAVORITES_NAME);
    case SHELF_MOST_READ: return T(SHELF_MOST_READ_NAME);
    case SHELF_NEW: return T(SHELF_NEW_NAME);
    case SHELF_UNREAD: return T(SHELF_UNREAD_NAME);
    case SHELF_FORGOTTEN: return T(SHELF_FORGOTTEN_NAME);
    case SHELF_FINISHED: return T(SHELF_FINISHED_NAME);
    case SHELF_TRASH: return T(TRASH);
    default: return T(STATISTICS);
    }
}

static const char *section_empty(int s) {
    if (s >= SHELF_COLLECTION) return T(COLLECTION_EMPTY);
    switch (s) {
    case SHELF_READING: return T(SHELF_READING_EMPTY);
    case SHELF_FAVORITES: return T(SHELF_FAVORITES_EMPTY);
    case SHELF_MOST_READ: return T(SHELF_MOST_READ_EMPTY);
    case SHELF_FORGOTTEN: return T(SHELF_FORGOTTEN_EMPTY);
    case SHELF_FINISHED: return T(SHELF_FINISHED_EMPTY);
    case SHELF_TRASH: return T(TRASH_IS_EMPTY);
    default: return T(SHELF_EMPTY);
    }
}

/* ---- choosing several ---- */

static void pick_range(int a, int b) {
    int from = K_MAX(K_MIN(a, b), 0), to = K_MIN(K_MAX(a, b), lib.count - 1);
    for (int i = from; i <= to; i++) lib.v[i]->book->picked = 1;
}

static void pick_toggle(int i) {
    lib.v[i]->book->picked = !lib.v[i]->book->picked;
    lib.cursor = lib.anchor = i;
}

/* ---- a document ---- */

static void card(int index, R r, int picking) {
    const LibItem *it = lib.v[index];
    float h;
    int failed;
    char title[300], label[64];
    Book *b = it->book;
    float ch = floorf(r.w * 1.42f);
    int id = (int)it->key, over = !ui.blocked && r_has(r, ui.mx, ui.my) && r_has(ui_clip(), ui.mx, ui.my);
    int cursor = lib.by_keys && index == lib.cursor;
    R cover = r_make(r.x, r.y, r.w, ch);
    R info = r_make(cover.x + cover.w - 40, cover.y + 6, 34, 34), star = r_make(info.x, info.y + 38, 34, 34), tick = r_make(cover.x + 6, cover.y + 6, 34, 34);
    if (over) lib.pointed = b;
    int buttons = !b->trashed && !picking;
    int on_button = over && (r_has(tick, ui.mx, ui.my) || (buttons && (r_has(info, ui.mx, ui.my) || r_has(star, ui.mx, ui.my))));
    int click = !on_button && ui_click(ui_id("lib.item", id), r, NULL);
    h = ui_anim(ui_id("lib.over", id), over || cursor ? 1.0f : 0.0f, 22);
    if (b->picked || cursor) ui_fill(r_make(r.x - 9, r.y - 9, r.w + 18, r.h + 12), b->picked ? theme.accent_soft : theme.hover, 13);
    cover.y -= 3 * h, info.y -= 3 * h, star.y -= 3 * h, tick.y -= 3 * h;
    ui_shadow(r_inset(cover, 4, 4), 8, 14 + 8 * h, 0.35f);
    GfxTexture *t = cover_get(it, (int)(r.w * ui.scale), (int)(ch * ui.scale), &failed);
    format_label(it->ext, label, sizeof(label));
    if (t) {
        float th = K_MIN(r.w * (float)t->h / (float)t->w, ch);
        if (th > ch * 0.96f) th = ch; /* better a hair taller than a strip above and below */
        if (th < ch - 1) ui_fill(cover, theme.raised, 7);
        ui_image(r_make(cover.x, cover.y + (ch - th) / 2, r.w, th), t, th < ch - 1 ? 0 : 7, 1);
    } else {
        ui_fill(cover, theme.raised, 7);
        R c = r_center(cover, r.w, 70);
        ui_icon(r_top(&c, 44), ICON_FILE, 34, theme.muted);
        ui_text(c, label, FONT_STRONG, theme.muted, UI_CENTER);
    }
    if (over || picking) {
        float near_it;
        R k = r_inset(tick, 4, 4);
        u32 tid = ui_id("lib.tick", id);
        if (ui_click(tid, tick, &near_it)) pick_toggle(index);
        ui_fill(k, b->picked ? theme.accent : ui_alpha(ui_mix(theme.raised, theme.active, near_it), 0.94f), 13);
        ui_icon(k, ICON_CHECK, 17, b->picked ? theme.on_accent : ui_alpha(theme.muted, 0.4f + 0.6f * near_it));
        if (ui.hot == tid) ui_tooltip(tick, T(SELECT));
    }
    if (buttons && ((h > 0.01f && !cursor) || over)) { /* over: a tap presses before anything has appeared */
        ui_fill(r_inset(info, 2, 2), ui_alpha(theme.raised, h * 0.94f), 9);
        ui_fill(r_inset(star, 2, 2), ui_alpha(theme.raised, h * 0.94f), 9);
        if (over && ui_icon_button(ui_id("lib.info", id), r_inset(info, 2, 2), ICON_INFO, T(DETAILS), 0)) app_show_book(b);
        if (over && ui_icon_button(ui_id("lib.star", id), r_inset(star, 2, 2), ICON_STAR, b->favorite ? T(FAVORITE_REMOVE) : T(FAVORITE_ADD), b->favorite)) {
            b->favorite = !b->favorite;
            books_changed();
        }
    } else if (b->favorite && !b->trashed) {
        ui_fill(r_inset(info, 4, 4), ui_alpha(theme.raised, 0.9f), 9);
        ui_icon(info, ICON_STAR, 17, theme.accent);
    }
    float y = cover.y + ch + 6 + 3 * h;
    if (b->finished) {
        ui_icon(r_make(r.x, y - 2, 18, 18), ICON_DONE, 15, theme.accent);
        ui_text(r_make(r.x + 21, y - 2, r.w - 21, 18), T(FINISHED_MARK), FONT_SMALL, theme.accent, UI_LEFT);
        y += 18;
    } else if (b->progress > 0 && b->opened) {
        ui_progress(r_make(r.x, y + 2, r.w, 4), b->progress);
        y += 10;
    }
    book_title(b, title, sizeof(title));
    y += ui_text_wrap(r_make(r.x + 1, y, r.w - 2, 0), title, FONT_BODY, ui_mix(theme.text, theme.accent, h), 2);
    ui_text(r_make(r.x + 1, y, r.w - 2, 19), book_author(b), FONT_SMALL, theme.muted, UI_LEFT);
    if (over && ui.right_pressed) {
        lib.cursor = lib.anchor = index;
        library_menu(b, ui.mx, ui.my);
    }
    if (!click) return;
    if (ui.shift) {
        pick_range(lib.anchor < 0 ? index : lib.anchor, index);
        lib.cursor = index;
    } else if (ui.ctrl || picking) {
        pick_toggle(index);
    } else if (b->trashed) {
        library_menu(b, ui.mx, ui.my);
    } else {
        lib.cursor = lib.anchor = index;
        app_open_document(it->path);
    }
}

/* ---- above the list ---- */

static void empty(R r, const char *title, const char *hint) {
    R c = r_center(r, K_MIN(r.w - 40, 520), 200);
    ui_icon(r_top(&c, 60), lib.section == SHELF_TRASH ? ICON_TRASH : lib.section >= SHELF_COLLECTION ? ICON_COLLECTION : ICON_LIBRARY, 44, theme.muted);
    ui_text(r_top(&c, 32), title, FONT_HEADING, theme.text, UI_CENTER);
    ui_text_wrap(r_center(c, K_MIN(c.w, ui_text_width(hint, FONT_BODY) + 4), c.h), hint, FONT_BODY, theme.muted, 0);
}

static void heading(R head) {
    char s[96], n[16];
    if (lib.section == SHELF_TRASH) {
        if (ui_button(ui_id("lib.empty", 0), r_right(&head, ui_button_width(T(TRASH_EMPTY))), T(TRASH_EMPTY), BTN_NORMAL, trash_count() > 0)) trash_empty();
    } else {
        if (ui_button(ui_id("lib.open", 0), r_right(&head, ui_button_width(T(OPEN_FILE))), T(OPEN_FILE), BTN_PRIMARY, 1)) app_browse(BROWSE_DOCUMENT);
        r_right(&head, 8);
        if (ui_button(ui_id("lib.folder", 0), r_right(&head, ui_button_width(T(ADD_FOLDER))), T(ADD_FOLDER), BTN_NORMAL, 1)) app_browse(BROWSE_LIBRARY);
    }
    r_right(&head, 8);
    u32 field = ui_id("lib.search", 0);
    if (ui.focus == field && ui_key(VK_ESCAPE, 0)) lib.query[0] = 0, ui_focus(0), restart();
    if (ui_text_field(field, r_right(&head, K_MIN(260, head.w * 0.5f)), lib.query, sizeof(lib.query), T(LIBRARY_SEARCH), ICON_SEARCH)) restart();
    if (ui_key('F', 1)) ui_focus(field);
    r_right(&head, 8);
    const char *name = library_section_name(lib.section);
    ui_text(r_left(&head, K_MIN(ui_text_width(name, FONT_TITLE) + 14, head.w)), name, FONT_TITLE, theme.text, UI_LEFT);
    snprintf(n, sizeof(n), "%d", lib.count);
    head.y += 4;
    int scanning = library_scanning() == 2 || (library_scanning() && !lib.count);
    const char *count = scanning ? T(LIBRARY_SCANNING) : lib.count == 1 ? T(LIBRARY_COUNT_ONE) : tr_fill(s, sizeof(s), T(LIBRARY_COUNT), n, NULL);
    if (head.w > 90) ui_text(head, count, FONT_BODY, theme.muted, UI_LEFT);
}

/* Which kinds of document are shown: it opens a menu. */
static void type_button(R r) {
    float h;
    int on = lib.type[0] != 0;
    float x = r.x + r.w, y = r.y + r.h + 4; /* there is no room to the right: it opens to the left */
    if (ui_click(ui_id("lib.type", 0), r, &h)) library_types_menu(x, y);
    ui_fill(r, on ? theme.accent_soft : ui_mix(theme.hover, theme.active, h), 9);
    u32 fg = on ? theme.accent : ui_mix(theme.muted, theme.text, 0.5f + h / 2);
    ui_icon(r_left(&r, 34), ICON_FILTER, 17, fg);
    ui_icon(r_right(&r, 28), ICON_DOWN, 14, fg);
    ui_text(r, on ? lib.type : T(TYPES_ALL), FONT_BODY, fg, UI_LEFT);
}

static void order(R row, int sort, int back) {
    type_button(r_right(&row, K_MIN(ui_text_width(lib.type[0] ? lib.type : T(TYPES_ALL), FONT_BODY) + 72, 220)));
    r_right(&row, 10);
    if (!shelf_sortable(lib.section)) return;
    const char *names[SORTS] = {T(SORT_TITLE_NAME), T(SORT_AUTHOR_NAME), T(SORT_RECENT_NAME), T(SORT_ADDED_NAME), T(SORT_SIZE_NAME)};
    int up = sort_ascending((ShelfSort)sort, back >> sort & 1);
    const char *label = up ? T(ASCENDING) : T(DESCENDING);
    if (ui_segments(ui_id("lib.sort", 0), r_left(&row, K_MIN(row.w - 44, 520)), names, SORTS, &sort)) {
        setting_set_num("library.sort", sort);
        restart();
    }
    r_left(&row, 8);
    float over;
    int words = row.w > ui_text_width(label, FONT_BODY) + 48;
    R turn = r_left(&row, words ? ui_text_width(label, FONT_BODY) + 48 : 36);
    if (ui_click(ui_id("lib.turn", 0), turn, &over)) {
        setting_set_num("library.reversed", back ^ 1 << sort);
        restart();
    }
    if (!words && ui.hot == ui_id("lib.turn", 0)) ui_tooltip(turn, label);
    ui_fill(turn, ui_alpha(theme.hover, over), 9);
    u32 fg = ui_mix(theme.muted, theme.text, over);
    ui_icon(r_left(&turn, 36), up ? ICON_ASCENDING : ICON_DESCENDING, 18, fg);
    if (words) ui_text(turn, label, FONT_BODY, fg, UI_LEFT);
}

/* ---- the grid ---- */

typedef struct Grid { R r; int cols; float w, h; } Grid;

static R place(const Grid *g, int k) {
    return r_make(g->r.x + 28 + (float)(k % g->cols) * (g->w + GAP), g->r.y + 12 + (float)(k / g->cols) * g->h - lib.scroll.y, g->w, g->h - 22);
}

static void show_cursor(const Grid *g) {
    R c = place(g, lib.cursor);
    float y = c.y + lib.scroll.y - lib.scroll.target; /* where it will be */
    if (y < g->r.y + 12) lib.scroll.target -= g->r.y + 12 - y;
    if (y + c.h > g->r.y + g->r.h - 12) lib.scroll.target += y + c.h - g->r.y - g->r.h + 12;
}

static void keys(const Grid *g) {
    int picks;
    if (ui_typing()) return;
    if (ui_key('A', 1)) pick_range(0, lib.count - 1);
    if (ui_key(VK_DELETE, 0)) library_delete_key();
    if (ui_key(VK_F2, 0)) library_rename_key();
    library_picked(&picks);
    if (picks && ui_key(VK_ESCAPE, 0)) library_pick_none();
    if (ui_keys_taken()) return;
    int page = K_MAX((int)(g->r.h / g->h), 1) * g->cols;
    for (int m = 0; m <= 2; m += 2) { /* with Shift, everything in between */
        int by = ui_key(VK_RIGHT, m) - ui_key(VK_LEFT, m) + g->cols * (ui_key(VK_DOWN, m) - ui_key(VK_UP, m)) + page * (ui_key(VK_NEXT, m) - ui_key(VK_PRIOR, m));
        int home = ui_key(VK_HOME, m), end = ui_key(VK_END, m), to = lib.cursor < 0 ? 0 : lib.cursor + by;
        if (!by && !home && !end) continue;
        if ((by == g->cols || by == -g->cols) && lib.cursor >= 0 && (to < 0 || to >= lib.count)) to = lib.cursor;
        to = K_CLAMP(home ? 0 : end ? lib.count - 1 : to, 0, lib.count - 1);
        if (m) {
            if (lib.anchor < 0) lib.anchor = K_MAX(lib.cursor, 0);
            library_pick_none();
            pick_range(lib.anchor, to);
        } else {
            lib.anchor = to;
        }
        lib.cursor = to;
        lib.by_keys = 1;
        show_cursor(g);
    }
    if (!lib.by_keys || lib.cursor < 0 || lib.cursor >= lib.count) return;
    if (ui_key(VK_SPACE, 0)) pick_toggle(lib.cursor);
    const LibItem *it = lib.v[lib.cursor];
    R c = place(g, lib.cursor);
    int go = ui_key(VK_RETURN, 0);
    if (ui_key(VK_APPS, 0) || ui_key(VK_F10, 2) || (go && it->book->trashed)) library_menu(it->book, c.x + 40, c.y + 40);
    else if (go) app_open_document(it->path);
}

/* Dragging from an empty place chooses what the rectangle touches. While it is
 * being drawn those have the second bit of `picked`. */
static void band(const Grid *g) {
    static float x0, y0;
    u32 id = ui_id("lib.band", 0);
    int inside = !ui.blocked && r_has(g->r, ui.mx, ui.my) && ui.mx < g->r.x + g->r.w - 18;
    if (inside && !ui.active && !ui.hot) {
        if (ui.right_pressed) library_empty_menu();
        if (ui.pressed) {
            ui.active = id;
            x0 = ui.mx, y0 = ui.my + lib.scroll.y;
            if (!ui.ctrl && !ui.shift) library_pick_none();
        }
    }
    if (ui.active != id) return;
    float my = ui.my, past = my < g->r.y + 20 ? my - g->r.y - 20 : my > g->r.y + g->r.h - 20 ? my - g->r.y - g->r.h + 20 : 0;
    if (past != 0 && ui.down) {
        lib.scroll.y = lib.scroll.target = K_CLAMP(lib.scroll.target + past * 14 * ui.dt, 0, K_MAX(lib.scroll.content - g->r.h, 0));
        ui.animating = 1;
    }
    float ya = y0 - lib.scroll.y;
    R b = r_make(K_MIN(x0, ui.mx), K_MIN(ya, my), fabsf(ui.mx - x0), fabsf(my - ya));
    int drawn = b.w + b.h > 6;
    for (int i = 0; i < lib.count; i++) {
        R c = place(g, i);
        int *p = &lib.v[i]->book->picked, touch = drawn && b.x < c.x + c.w && b.x + b.w > c.x && b.y < c.y + c.h && b.y + b.h > c.y;
        *p = ui.released ? (*p & 1) | touch : (*p & 1) | touch << 1;
    }
    if (drawn) ui_fill(b, ui_alpha(theme.accent, 0.18f), 4);
}

static void grid(R r) {
    Grid g;
    int picks;
    float inner = r.w - 60;
    g.r = r;
    g.cols = K_MAX((int)((inner + GAP) / (150 + GAP)), 2);
    g.w = floorf((inner - GAP * (float)(g.cols - 1)) / (float)g.cols);
    g.h = floorf(g.w * 1.42f) + 100;
    if (ui.pressed) lib.by_keys = 0;
    keys(&g);
    library_picked(&picks);
    u32 id = ui_id("lib.scroll", 0);
    ui_scroll_begin(id, r, &lib.scroll);
    /* the bar is over the covers, and it is drawn after them */
    int covered = picks && r_has(library_bar_place(r, picks), ui.mx, ui.my);
    ui.blocked += covered;
    int first = K_MAX((int)((lib.scroll.y - 20) / g.h), 0) * g.cols; /* rows off the screen cost nothing */
    lib.first = lib.last = first;
    lib.shown_h = r.h;
    for (int k = first; k < lib.count; k++) {
        R c = place(&g, k);
        if (c.y - 10 > r.y + r.h) break;
        lib.last = k + 1;
        card(k, c, picks > 0);
    }
    band(&g);
    ui.blocked -= covered;
    ui_scroll_end(id, r, &lib.scroll, (float)((lib.count + g.cols - 1) / g.cols) * g.h + (picks ? 96 : 32));
    library_bar_draw(r);
}

void library_relist(void) {
    int sort = K_CLAMP((int)setting_num("library.sort", SORT_TITLE), 0, SORTS - 1);
    lib.count = shelf_list(lib.section, (ShelfSort)sort, (int)setting_num("library.reversed", 0) >> sort & 1, lib.query, lib.type, &lib.v);
}

void library_draw(R r) {
    if (lib.section < 0) {
        int s = (int)setting_num("library.section", 0);
        int more = s == SHELF_TRASH || (s >= SHELF_COLLECTION && collection_find(s - SHELF_COLLECTION));
        lib.section = more || (s >= 0 && s <= SHELVES) ? s : SHELF_ALL;
        k_strlcpy(lib.type, setting("library.type", ""), sizeof(lib.type));
    }
    library_side_draw(r_left(&r, r.w > 780 ? 218 : 62));
    if (lib.section == SHELVES) {
        stats_draw(r);
        return;
    }
    int sort = K_CLAMP((int)setting_num("library.sort", SORT_TITLE), 0, SORTS - 1);
    int back = (int)setting_num("library.reversed", 0); /* one bit for each order */
    library_relist();
    heading(r_inset(r_top(&r, 80), 28, 20));
    /* the search may just have changed */
    library_relist();
    if (lib.count || lib.type[0]) order(r_inset(r_top(&r, 44), 28, 5), sort, back);
    if (lib.section == SHELF_TRASH && lib.count) {
        char s[300], d[16];
        snprintf(d, sizeof(d), "%d", trash_days());
        R t = r_inset(r_top(&r, 34), 28, 2);
        ui_text(t, trash_days() ? tr_fill(s, sizeof(s), T(TRASH_HINT_DAYS), d, NULL) : T(TRASH_HINT), FONT_SMALL, theme.muted, UI_LEFT);
    }
    if (lib.count) {
        grid(r);
    } else if (lib.query[0]) {
        empty(r, T(LIBRARY_NO_MATCH), "");
    } else if (lib.type[0] && shelf_count(lib.section)) {
        const char *label = T(TYPES_SHOW_ALL);
        float w = ui_button_width(label);
        empty(r, T(TYPES_NONE), "");
        if (ui_button(ui_id("lib.type.all", 0), r_make(r.x + (r.w - w) / 2, r.y + r.h / 2 + 10, w, 36), label, BTN_NORMAL, 1)) lib.type[0] = 0, setting_set("library.type", NULL);
    } else if (lib.section != SHELF_ALL) {
        empty(r, library_section_name(lib.section), section_empty(lib.section));
    } else if (library_scanning()) {
        ui_spinner(r, theme.accent);
    } else {
        empty(r, T(LIBRARY_EMPTY), addons_count_kind(ADDON_FORMAT) ? T(LIBRARY_EMPTY_HINT) : T(LIBRARY_NO_FORMATS));
    }
}
