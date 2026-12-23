#include "addons/formats.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/covers.h"
#include "library/inspect.h"
#include "library/shelf.h"
#include "ui/icon.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

static UiScroll scroll;
static char query[128];
static int section = -1; /* a Shelf, or SHELVES for the statistics */

static void card(const LibItem *it, R r) {
    float h;
    int failed;
    char title[300], label[64];
    Book *b = it->book;
    float ch = floorf(r.w * 1.42f);
    int id = (int)it->key, over = !ui.blocked && r_has(r, ui.mx, ui.my) && r_has(ui_clip(), ui.mx, ui.my);
    R cover = r_make(r.x, r.y, r.w, ch);
    R info = r_make(cover.x + cover.w - 40, cover.y + 6, 34, 34), star = r_make(info.x, info.y + 38, 34, 34);
    int on_button = over && (r_has(info, ui.mx, ui.my) || r_has(star, ui.mx, ui.my));
    int click = !on_button && ui_click(ui_id("lib.item", id), r, NULL);
    h = ui_anim(ui_id("lib.over", id), over ? 1.0f : 0.0f, 22);
    cover.y -= 3 * h, info.y -= 3 * h, star.y -= 3 * h;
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
    if (h > 0.01f || over) { /* over: a tap presses before anything has appeared */
        ui_fill(r_inset(info, 2, 2), ui_alpha(theme.raised, h * 0.94f), 9);
        ui_fill(r_inset(star, 2, 2), ui_alpha(theme.raised, h * 0.94f), 9);
        if (over && ui_icon_button(ui_id("lib.info", id), r_inset(info, 2, 2), ICON_INFO, T(DETAILS), 0)) app_show_book(b);
        if (over && ui_icon_button(ui_id("lib.star", id), r_inset(star, 2, 2), ICON_STAR, b->favorite ? T(FAVORITE_REMOVE) : T(FAVORITE_ADD), b->favorite)) {
            b->favorite = !b->favorite;
            books_changed();
        }
    } else if (b->favorite) {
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
    if (click) app_open_document(it->path);
    if (over && !on_button && ui.right_pressed) app_show_book(b);
}

static const char *shelf_name(int s) {
    switch (s) {
    case SHELF_ALL: return T(SHELF_ALL_NAME);
    case SHELF_READING: return T(SHELF_READING_NAME);
    case SHELF_FAVORITES: return T(SHELF_FAVORITES_NAME);
    case SHELF_MOST_READ: return T(SHELF_MOST_READ_NAME);
    case SHELF_NEW: return T(SHELF_NEW_NAME);
    case SHELF_UNREAD: return T(SHELF_UNREAD_NAME);
    case SHELF_FORGOTTEN: return T(SHELF_FORGOTTEN_NAME);
    case SHELF_FINISHED: return T(SHELF_FINISHED_NAME);
    default: return T(STATISTICS);
    }
}

static const char *shelf_empty(int s) {
    switch (s) {
    case SHELF_READING: return T(SHELF_READING_EMPTY);
    case SHELF_FAVORITES: return T(SHELF_FAVORITES_EMPTY);
    case SHELF_MOST_READ: return T(SHELF_MOST_READ_EMPTY);
    case SHELF_FORGOTTEN: return T(SHELF_FORGOTTEN_EMPTY);
    case SHELF_FINISHED: return T(SHELF_FINISHED_EMPTY);
    default: return T(SHELF_EMPTY);
    }
}

static void sections(R r) {
    static const int order[SHELVES + 1] = {SHELF_ALL, SHELF_READING, SHELF_FAVORITES, SHELF_MOST_READ, SHELF_NEW, SHELF_UNREAD, SHELF_FORGOTTEN, SHELF_FINISHED, SHELVES};
    static const char *const icons[SHELVES + 1] = {ICON_LIBRARY, ICON_BOOK, ICON_STAR, ICON_FLAME, ICON_NEW, ICON_FILE, ICON_HOURGLASS, ICON_DONE, ICON_CHART};
    int compact = r.w < 100;
    R c = r_inset(r, 10, 14);
    for (int i = 0; i <= SHELVES; i++) {
        int s = order[i], on = s == section, n = s < SHELVES ? shelf_count((Shelf)s) : 0;
        float h;
        if (s == SHELVES) r_top(&c, 12);
        R row = r_top(&c, 38);
        r_top(&c, 3);
        if (ui_click(ui_id("lib.section", s), row, &h) && s != section) {
            section = s;
            scroll.y = scroll.target = 0;
            setting_set_num("library.section", s);
        }
        ui_fill(row, on ? theme.accent_soft : ui_alpha(theme.hover, h), 10);
        u32 fg = on ? theme.accent : ui_mix(theme.muted, theme.text, h);
        ui_icon(r_left(&row, compact ? row.w : 40), icons[i], 19, fg);
        if (compact) {
            if (ui.hot == ui_id("lib.section", s)) ui_tooltip(r_make(r.x + r.w, row.y, 10, 24), shelf_name(s));
            continue;
        }
        char count[16];
        snprintf(count, sizeof(count), "%d", n);
        if (n) ui_text(r_right(&row, 46), count, FONT_SMALL, theme.muted, UI_CENTER);
        ui_text(row, shelf_name(s), FONT_BODY, fg, UI_LEFT);
    }
}

static void empty(R r, const char *title, const char *hint) {
    R c = r_center(r, K_MIN(r.w - 40, 520), 200);
    ui_icon(r_top(&c, 60), ICON_LIBRARY, 44, theme.muted);
    ui_text(r_top(&c, 32), title, FONT_HEADING, theme.text, UI_CENTER);
    ui_text_wrap(r_center(c, K_MIN(c.w, ui_text_width(hint, FONT_BODY) + 4), c.h), hint, FONT_BODY, theme.muted, 0);
}

void library_draw(R r) {
    char s[96], n[16];
    if (section < 0) section = K_CLAMP((int)setting_num("library.section", 0), 0, SHELVES);
    R side = r_left(&r, r.w > 780 ? 218 : 62);
    ui_ground(side, theme.surface);
    sections(side);
    if (section == SHELVES) {
        stats_draw(r);
        return;
    }
    R head = r_inset(r_top(&r, 80), 28, 20);
    if (ui_button(ui_id("lib.open", 0), r_right(&head, ui_button_width(T(OPEN_FILE))), T(OPEN_FILE), BTN_PRIMARY, 1)) app_browse(BROWSE_DOCUMENT);
    r_right(&head, 8);
    if (ui_button(ui_id("lib.folder", 0), r_right(&head, ui_button_width(T(ADD_FOLDER))), T(ADD_FOLDER), BTN_NORMAL, 1)) app_browse(BROWSE_LIBRARY);
    r_right(&head, 8);
    ui_text_field(ui_id("lib.search", 0), r_right(&head, K_MIN(260, head.w * 0.5f)), query, sizeof(query), T(LIBRARY_SEARCH), ICON_SEARCH);
    if (ui_key('F', 1)) ui_focus(ui_id("lib.search", 0));
    r_right(&head, 8);

    int sort = K_CLAMP((int)setting_num("library.sort", SORT_TITLE), 0, SORTS - 1);
    const LibItem *const *v;
    int back = (int)setting_num("library.reversed", 0); /* one bit for each order */
    int count = shelf_list((Shelf)section, (ShelfSort)sort, back >> sort & 1, query, &v);
    ui_text(r_left(&head, K_MIN(ui_text_width(shelf_name(section), FONT_TITLE) + 14, head.w)), shelf_name(section), FONT_TITLE, theme.text, UI_LEFT);
    snprintf(n, sizeof(n), "%d", count);
    head.y += 4;
    if (head.w > 90) ui_text(head, library_scanning() == 2 || (library_scanning() && !count) ? T(LIBRARY_SCANNING) : count == 1 ? T(LIBRARY_COUNT_ONE) : tr_fill(s, sizeof(s), T(LIBRARY_COUNT), n, NULL), FONT_BODY, theme.muted, UI_LEFT);

    if (shelf_sortable((Shelf)section) && count) {
        const char *names[SORTS] = {T(SORT_TITLE_NAME), T(SORT_AUTHOR_NAME), T(SORT_RECENT_NAME), T(SORT_ADDED_NAME), T(SORT_SIZE_NAME)};
        R row = r_inset(r_top(&r, 44), 28, 5);
        int up = sort_ascending((ShelfSort)sort, back >> sort & 1);
        const char *label = up ? T(ASCENDING) : T(DESCENDING);
        if (ui_segments(ui_id("lib.sort", 0), r_left(&row, K_MIN(row.w - 44, 520)), names, SORTS, &sort)) {
            setting_set_num("library.sort", sort);
            scroll.y = scroll.target = 0;
        }
        r_left(&row, 8);
        float over;
        int words = row.w > ui_text_width(label, FONT_BODY) + 60;
        R turn = r_left(&row, words ? ui_text_width(label, FONT_BODY) + 48 : 36);
        if (ui_click(ui_id("lib.turn", 0), turn, &over)) {
            setting_set_num("library.reversed", back ^ 1 << sort);
            scroll.y = scroll.target = 0;
        }
        if (!words && ui.hot == ui_id("lib.turn", 0)) ui_tooltip(turn, label);
        ui_fill(turn, ui_alpha(theme.hover, over), 9);
        u32 fg = ui_mix(theme.muted, theme.text, over);
        ui_icon(r_left(&turn, 36), up ? ICON_ASCENDING : ICON_DESCENDING, 18, fg);
        if (words) ui_text(turn, label, FONT_BODY, fg, UI_LEFT);
    }
    if (!count) {
        if (query[0]) empty(r, T(LIBRARY_NO_MATCH), "");
        else if (section != SHELF_ALL) empty(r, shelf_name(section), shelf_empty(section));
        else if (library_scanning()) ui_spinner(r, theme.accent);
        else empty(r, T(LIBRARY_EMPTY), addons_count_kind(ADDON_FORMAT) ? T(LIBRARY_EMPTY_HINT) : T(LIBRARY_NO_FORMATS));
        return;
    }
    float gap = 24, inner = r.w - 60;
    int cols = K_MAX((int)((inner + gap) / (150 + gap)), 2);
    float w = floorf((inner - gap * (float)(cols - 1)) / (float)cols), h = floorf(w * 1.42f) + 100;
    u32 id = ui_id("lib.scroll", 0);
    ui_scroll_begin(id, r, &scroll);
    int first = K_MAX((int)((scroll.y - 20) / h), 0) * cols; /* rows off the screen cost nothing */
    for (int k = first; k < count; k++) {
        float y = r.y + 10 + (float)(k / cols) * h - scroll.y;
        if (y > r.y + r.h) break;
        card(v[k], r_make(r.x + 28 + (float)(k % cols) * (w + gap), y, w, h - 22));
    }
    ui_scroll_end(id, r, &scroll, (float)((count + cols - 1) / cols) * h + 30);
}
