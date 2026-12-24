/* The library in rows: a line for each document, with the columns one chooses. */
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/collections.h"
#include "library/covers.h"
#include "ui/icon.h"
#include "views/browser_state.h"
#include "views/library_parts.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

typedef enum { COL_AUTHOR, COL_SERIES, COL_COLLECTIONS, COL_TAGS, COL_TYPE, COL_PROGRESS, COL_TIME, COL_PAGES, COL_SIZE, COL_OPENED, COL_ADDED, COLS } Column;

/* w: the least it needs; the wide ones share what is left. */
static const struct { float w; int wide, sort, right; } about[COLS] = {
    [COL_AUTHOR] = {130, 1, SORT_AUTHOR, 0}, [COL_SERIES] = {110, 1, SORT_SERIES, 0}, [COL_COLLECTIONS] = {110, 1, SORTS, 0}, [COL_TAGS] = {110, 1, SORTS, 0},
    [COL_TYPE] = {86, 0, SORT_TYPE, 0}, [COL_PROGRESS] = {104, 0, SORT_PROGRESS, 0}, [COL_TIME] = {104, 0, SORT_TIME, 1}, [COL_PAGES] = {78, 0, SORT_PAGES, 1},
    [COL_SIZE] = {80, 0, SORT_SIZE, 1}, [COL_OPENED] = {98, 0, SORT_RECENT, 1}, [COL_ADDED] = {98, 0, SORT_ADDED, 1},
};
#define USUAL (1 << COL_AUTHOR | 1 << COL_TYPE | 1 << COL_PROGRESS | 1 << COL_PAGES | 1 << COL_SIZE | 1 << COL_OPENED | 1 << COL_ADDED)
#define LEFT 72.0f  /* the mark and the cover */
#define RIGHT 72.0f /* the two buttons */
#define TITLE 210.0f

static float width[COLS], title_width; /* 0 = not shown; for the present frame */

static const char *name_of(int c) {
    switch (c) {
    case COL_AUTHOR: return T(SORT_AUTHOR_NAME);
    case COL_SERIES: return T(SERIES);
    case COL_COLLECTIONS: return T(COLLECTIONS);
    case COL_TAGS: return T(TAGS);
    case COL_TYPE: return T(TYPE);
    case COL_PROGRESS: return T(PROGRESS);
    case COL_TIME: return T(TIME_READ);
    case COL_PAGES: return T(PAGES);
    case COL_SIZE: return T(SORT_SIZE_NAME);
    case COL_OPENED: return T(SORT_RECENT_NAME);
    default: return T(SORT_ADDED_NAME);
    }
}

static int chosen(void) { return (int)setting_num("library.columns", USUAL); }

/* When there is no room for all, the ones that say least give way. */
static void measure(float w) {
    static const int first[COLS] = {COL_AUTHOR, COL_TYPE, COL_PROGRESS, COL_SIZE, COL_OPENED, COL_COLLECTIONS, COL_TAGS, COL_SERIES, COL_PAGES, COL_ADDED, COL_TIME};
    int on = chosen(), shares = 2; /* the title takes two */
    float room = w - LEFT - RIGHT - TITLE;
    memset(width, 0, sizeof(width));
    for (int i = 0; i < COLS; i++) {
        int c = first[i];
        float need = K_MAX(about[c].w, about[c].wide ? 0 : ui_text_width(name_of(c), FONT_SMALL) + 34);
        if (!(on >> c & 1) || need > room) continue;
        width[c] = need;
        room -= need;
        shares += about[c].wide;
    }
    float share = floorf(K_MAX(room, 0) / (float)shares);
    for (int c = 0; c < COLS; c++)
        if (width[c] > 0 && about[c].wide) width[c] += share, room -= share;
    title_width = TITLE + room;
}

/* ---- the names ---- */

static void column_chosen(int id, void *user) {
    (void)user;
    if (id > COLS) setting_set("library.columns", NULL);
    else setting_set_num("library.columns", chosen() ^ 1 << (id - 1));
}

static void columns_menu(float x, float y) {
    UiMenuItem v[COLS + 1];
    memset(v, 0, sizeof(v));
    for (int c = 0; c < COLS; c++) v[c].id = c + 1, v[c].label = name_of(c), v[c].checked = chosen() >> c & 1;
    v[COLS].id = COLS + 1, v[COLS].icon = ICON_RETURN, v[COLS].label = T(COLUMNS_USUAL), v[COLS].gap = 1;
    ui_menu(x, y, v, COLS + 1, column_chosen, NULL);
}

static void head(R r, int index, const char *name, int sort, int right) {
    int reversed, on = sort < SORTS && library_sort(&reversed) == (ShelfSort)sort;
    float h = 0;
    r = r_inset(r, 8, 0);
    if (sort < SORTS && ui_click(ui_id("lib.column", index), r, &h)) library_sort_by((ShelfSort)sort);
    u32 fg = on ? theme.accent : ui_mix(theme.muted, theme.text, h);
    if (on) {
        float w = K_MIN(ui_text_width(name, FONT_SMALL), r.w - 16);
        ui_icon(r_make(right ? r.x + r.w - w - 18 : r.x + w + 4, r.y, 14, r.h), sort_ascending((ShelfSort)sort, reversed) ? ICON_UP : ICON_DOWN, 11, fg);
        if (!right) r.w = w + 2;
    }
    ui_text(r, name, FONT_SMALL, fg, right ? UI_RIGHT : UI_LEFT);
}

void library_list_head(R r) {
    if (!ui.blocked && ui.right_pressed && r_has(r, ui.mx, ui.my)) columns_menu(ui.mx, ui.my);
    measure(r.w);
    R b = r_center(r_right(&r, RIGHT), 32, 28);
    if (ui_icon_button(ui_id("lib.columns", 0), b, ICON_SETTINGS, T(COLUMNS), 0)) columns_menu(b.x + b.w, b.y + b.h + 4);
    r_left(&r, LEFT);
    head(r_left(&r, title_width), COLS, T(SORT_TITLE_NAME), SORT_TITLE, 0);
    for (int c = 0; c < COLS; c++)
        if (width[c] > 0) head(r_left(&r, width[c]), c, name_of(c), about[c].sort, about[c].right);
}

/* ---- a document ---- */

static void collections_text(const Book *b, char *out, size_t size) {
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i < b->nin && n < size; i++) {
        const Collection *c = collection_find(b->in[i]);
        if (c) n += (size_t)snprintf(out + n, size - n, "%s%s", n ? ", " : "", c->name);
    }
}

static void progress(R r, const Book *b) {
    char s[16];
    if (b->finished) {
        ui_icon(r_left(&r, 18), ICON_DONE, 16, theme.accent);
        r_left(&r, 4);
        ui_text(r, T(FINISHED_MARK), FONT_SMALL, theme.accent, UI_LEFT);
    } else if (b->opened && b->progress > 0) {
        snprintf(s, sizeof(s), "%d%%", (int)(K_CLAMP(b->progress, 0, 1) * 100 + 0.5f));
        ui_text(r_right(&r, 36), s, FONT_SMALL, theme.muted, UI_RIGHT);
        r_right(&r, 6);
        ui_progress(r_center(r, r.w, 4), b->progress);
    }
}

static void cell(R r, int c, const LibItem *it) {
    const Book *b = it->book;
    char s[300] = "";
    const char *text = s;
    r = r_inset(r, 8, 0);
    switch (c) {
    case COL_AUTHOR: text = book_author(b); break;
    case COL_SERIES: text = book_series(b); break;
    case COL_COLLECTIONS: collections_text(b, s, sizeof(s)); break;
    case COL_TAGS: text = b->tags ? b->tags : ""; break;
    case COL_TYPE: format_label(it->ext, s, sizeof(s)); break;
    case COL_PROGRESS: progress(r, b); return;
    case COL_TIME: if (b->seconds >= 30) duration_text(b->seconds, s, sizeof(s)); break;
    case COL_PAGES: if (item_pages(it)) number_text(item_pages(it), s, sizeof(s)); break;
    case COL_SIZE: size_text(it->size, s, sizeof(s)); break;
    case COL_OPENED: if (b->opened) date_text(b->opened, s, sizeof(s)); break;
    default: if (b->added) date_text(b->added, s, sizeof(s));
    }
    ui_text(r, text, FONT_SMALL, theme.muted, about[c].right ? UI_RIGHT : UI_LEFT);
}

static void small_cover(R r, const LibItem *it) {
    int failed;
    GfxTexture *t = cover_get(it, (int)(r.w * ui.scale), (int)(r.h * ui.scale), &failed);
    if (t) {
        float h = K_MIN(r.w * (float)t->h / (float)t->w, r.h);
        ui_image(r_center(r, r.w, h), t, 3, 1);
    } else {
        ui_fill(r, theme.raised, 3);
        ui_icon(r, ICON_FILE, 15, theme.muted);
    }
}

void library_list_row(int i, R r, int picking) {
    const LibItem *it = lib.v[i];
    Book *b = it->book;
    char title[300];
    int id = (int)it->key, over = !ui.blocked && r_has(r, ui.mx, ui.my) && r_has(ui_clip(), ui.mx, ui.my), cursor = lib.by_keys && i == lib.cursor;
    int buttons = !b->trashed && !picking;
    R in = r, tick = r_center(r_left(&in, 38), 32, 32), cover = r_center(r_left(&in, LEFT - 38), 26, 36), right = r_inset(r_right(&in, RIGHT), 2, 6);
    R star = r_left(&right, 34), info = r_left(&right, 34);
    int on_button = over && (r_has(tick, ui.mx, ui.my) || (buttons && (r_has(info, ui.mx, ui.my) || r_has(star, ui.mx, ui.my))));
    if (over) lib.pointed = b;
    int click = !on_button && ui_click(ui_id("lib.item", id), r, NULL);
    float h = ui_anim(ui_id("lib.over", id), over || cursor ? 1.0f : 0.0f, 22);
    ui_fill(r, b->picked ? theme.accent_soft : ui_alpha(theme.hover, h), 9);
    if (over || picking) {
        float near_it;
        u32 tid = ui_id("lib.tick", id);
        R k = r_inset(tick, 4, 4);
        if (ui_click(tid, tick, &near_it)) library_pick_toggle(i);
        ui_fill(k, b->picked ? theme.accent : ui_mix(theme.raised, theme.active, near_it), 12);
        ui_icon(k, ICON_CHECK, 16, b->picked ? theme.on_accent : ui_alpha(theme.muted, 0.4f + 0.6f * near_it));
        if (ui.hot == tid) ui_tooltip(tick, T(SELECT));
    }
    small_cover(cover, it);
    book_title(b, title, sizeof(title));
    ui_text(r_inset(r_left(&in, title_width), 8, 0), title, FONT_BODY, ui_mix(theme.text, theme.accent, h), UI_LEFT);
    for (int c = 0; c < COLS; c++)
        if (width[c] > 0) cell(r_left(&in, width[c]), c, it);
    if (buttons && over) {
        if (ui_icon_button(ui_id("lib.star", id), star, ICON_STAR, b->favorite ? T(FAVORITE_REMOVE) : T(FAVORITE_ADD), b->favorite)) b->favorite = !b->favorite, books_changed();
        if (ui_icon_button(ui_id("lib.info", id), info, ICON_INFO, T(DETAILS), 0)) app_show_book(b);
    } else if (b->favorite && !b->trashed) {
        ui_icon(star, ICON_STAR, 17, theme.accent);
    }
    library_press(i, click, over, picking);
}