/* Above the documents: in what order, which of them, and how they are shown. */
#include "core/i18n.h"
#include "core/settings.h"
#include "library/collections.h"
#include "ui/icon.h"
#include "views/library_parts.h"

#include <stdio.h>

void library_tools_load(void) {
    ShelfFilter *f = &lib.filter;
    k_strlcpy(f->type, setting("library.type", ""), sizeof(f->type));
    k_strlcpy(f->tag, setting("library.tag", ""), sizeof(f->tag));
    f->in = (int)setting_num("library.in", 0);
    f->state = K_CLAMP((int)setting_num("library.state", 0), STATE_ANY, STATE_FINISHED);
    f->favorite = setting_num("library.favorite", 0) != 0;
    lib.list = setting_num("library.list", 0) != 0;
}

/* ---- what applies in this section ---- */

static int has_states(void) { return lib.section >= SHELF_COLLECTION || lib.section == SHELF_ALL || lib.section == SHELF_FAVORITES || lib.section == SHELF_MOST_READ || lib.section == SHELF_NEW; }
static int has_collections(void) { return lib.section < SHELVES && collections_count(); }
static int has_tags(void) { return lib.section != SHELF_TRASH && shelf_tagged(); }

ShelfFilter library_filter(void) {
    ShelfFilter f = lib.filter;
    if (!has_states()) f.state = f.favorite = 0;
    if (lib.section == SHELF_FAVORITES) f.favorite = 0;
    if (!has_collections() || (f.in > 0 && !collection_find(f.in))) f.in = 0;
    if (!has_tags()) f.tag[0] = 0;
    return f;
}

int library_filtered(void) {
    ShelfFilter f = library_filter();
    return f.type[0] || f.tag[0] || f.in || f.state || f.favorite;
}

static void changed(void) {
    const ShelfFilter *f = &lib.filter;
    setting_set("library.type", f->type[0] ? f->type : NULL);
    setting_set("library.tag", f->tag[0] ? f->tag : NULL);
    setting_set_num("library.in", f->in);
    setting_set_num("library.state", f->state);
    setting_set_num("library.favorite", f->favorite);
    library_restart();
}

void library_filter_clear(void) {
    ShelfFilter *f = &lib.filter;
    f->type[0] = f->tag[0] = 0;
    f->in = f->state = f->favorite = 0;
    changed();
}

/* ---- order ---- */

ShelfSort library_sort(int *reversed) {
    int own = shelf_has_order(lib.section);
    int sort = K_CLAMP((int)setting_num(own ? "library.sort.own" : "library.sort", own ? SORT_OWN : SORT_TITLE), own ? SORT_OWN : SORT_TITLE, SORTS - 1);
    *reversed = sort < 0 ? 0 : (int)setting_num("library.reversed", 0) >> sort & 1; /* one bit for each order */
    return (ShelfSort)sort;
}

void library_sort_by(ShelfSort sort) {
    int reversed;
    if (library_sort(&reversed) == sort && sort >= 0) setting_set_num("library.reversed", (int)setting_num("library.reversed", 0) ^ 1 << sort);
    else setting_set_num(shelf_has_order(lib.section) ? "library.sort.own" : "library.sort", sort);
    library_restart();
}

static const char *sort_name(int sort) {
    switch (sort) {
    case SORT_TITLE: return T(SORT_TITLE_NAME);
    case SORT_AUTHOR: return T(SORT_AUTHOR_NAME);
    case SORT_RECENT: return T(SORT_RECENT_NAME);
    case SORT_ADDED: return T(SORT_ADDED_NAME);
    case SORT_SIZE: return T(SORT_SIZE_NAME);
    case SORT_TYPE: return T(TYPE);
    case SORT_PROGRESS: return T(PROGRESS);
    case SORT_PAGES: return T(PAGES);
    case SORT_TIME: return T(TIME_READ);
    case SORT_SERIES: return T(SERIES);
    default: return T(SORT_OWN_NAME);
    }
}

static void sort_chosen(int id, void *user) {
    int reversed;
    (void)user;
    if (library_sort(&reversed) != (ShelfSort)(id - 2)) library_sort_by((ShelfSort)(id - 2));
}

static void sort_menu(float x, float y) {
    static const int order[] = {SORT_OWN, SORT_TITLE, SORT_AUTHOR, SORT_SERIES, SORT_TYPE, SORT_RECENT, SORT_ADDED, SORT_PROGRESS, SORT_TIME, SORT_PAGES, SORT_SIZE};
    UiMenuItem v[K_COUNT(order)];
    int n = 0, reversed, sort = library_sort(&reversed);
    memset(v, 0, sizeof(v));
    for (int i = !shelf_has_order(lib.section); i < K_COUNT(order); i++, n++) v[n].id = order[i] + 2, v[n].label = sort_name(order[i]), v[n].checked = order[i] == sort;
    ui_menu(x, y, v, n, sort_chosen, NULL);
}

/* ---- the menus of the filters: each choice says how many there would be ---- */

static struct { UiMenuItem v[UI_MENU_MOST]; char counts[UI_MENU_MOST][16]; int n; } m;
static ShelfName names[UI_MENU_MOST];

static UiMenuItem *choice(int id, const char *icon, const char *label, int checked, const ShelfFilter *would) {
    UiMenuItem *e = &m.v[m.n];
    memset(e, 0, sizeof(*e));
    snprintf(m.counts[m.n], sizeof(m.counts[0]), "%d", shelf_count_with(lib.section, would));
    e->id = id, e->icon = icon, e->label = label, e->checked = checked, e->keys = m.counts[m.n++];
    return e;
}

static void name_chosen(int id, void *field) {
    k_strlcpy(field, id > 1 ? names[id - 2].name : "", sizeof(lib.filter.type));
    changed();
}

static void names_menu(float x, float y, int tags) {
    ShelfFilter f = library_filter();
    char *would = tags ? f.tag : f.type, was[64];
    int n = tags ? shelf_tags(lib.section, names, UI_MENU_MOST - 1) : shelf_types(lib.section, names, UI_MENU_MOST - 1);
    k_strlcpy(was, would, sizeof(was));
    would[0] = m.n = 0;
    choice(1, ICON_LIBRARY, tags ? T(TAGS_ALL) : T(TYPES_ALL), !was[0], &f);
    for (int i = 0; i < n; i++) {
        k_strlcpy(would, names[i].name, sizeof(f.type));
        choice(i + 2, tags ? ICON_TAG : ICON_FILE, names[i].name, !k_stricmp(names[i].name, was), &f);
    }
    ui_menu(x, y, m.v, m.n, name_chosen, tags ? lib.filter.tag : lib.filter.type);
}

static void in_chosen(int id, void *user) {
    (void)user;
    lib.filter.in = id == 1 ? 0 : id == 2 ? IN_NONE : id - SHELF_COLLECTION;
    changed();
}

static void collections_menu(float x, float y) {
    ShelfFilter f = library_filter();
    int was = f.in;
    m.n = f.in = 0;
    choice(1, ICON_LIBRARY, T(COLLECTIONS_ALL), !was, &f);
    for (int i = 0; i < collections_count() && m.n < UI_MENU_MOST - 1; i++) {
        const Collection *c = collections_at(i);
        f.in = c->id;
        choice(SHELF_COLLECTION + c->id, ICON_COLLECTION, c->name, was == c->id, &f);
    }
    f.in = IN_NONE;
    choice(2, ICON_MINUS, T(COLLECTIONS_NONE), was == IN_NONE, &f)->gap = 1;
    ui_menu(x, y, m.v, m.n, in_chosen, NULL);
}

static const char *state_name(int s) { return s == STATE_UNREAD ? T(SHELF_UNREAD_NAME) : s == STATE_READING ? T(STATE_STARTED) : s == STATE_FINISHED ? T(FINISHED_MARK) : T(STATES_ALL); }

static void state_chosen(int id, void *user) {
    (void)user;
    if (id == 9) lib.filter.favorite = !lib.filter.favorite;
    else lib.filter.state = id - 1;
    changed();
}

static void states_menu(float x, float y) {
    static const char *const icons[] = {ICON_LIBRARY, ICON_FILE, ICON_BOOK, ICON_DONE};
    ShelfFilter f = library_filter();
    int was = f.state;
    m.n = 0;
    for (f.state = STATE_ANY; f.state <= STATE_FINISHED; f.state++) choice(f.state + 1, icons[f.state], state_name(f.state), f.state == was, &f);
    f.state = was;
    int only = f.favorite;
    f.favorite = 1;
    if (lib.section != SHELF_FAVORITES) choice(9, ICON_STAR, T(FAVORITES_ONLY), only, &f)->gap = 1;
    ui_menu(x, y, m.v, m.n, state_chosen, NULL);
}

/* ---- the row ---- */

typedef struct Drop { const char *icon, *label; int on; void (*open)(float x, float y); } Drop;

static void types_open(float x, float y) { names_menu(x, y, 0); }
static void tags_open(float x, float y) { names_menu(x, y, 1); }

static float drop_width(const Drop *d, int words) { return words ? K_MIN(ui_text_width(d->label, FONT_BODY) + 68, 210) : 52; }

/* It says what is chosen, and opens a menu. */
static void drop(int i, const Drop *d, R r, int words) {
    float h;
    u32 id = ui_id("lib.drop", i);
    /* near the right side there is no room: it opens to the left */
    if (ui_click(id, r, &h)) d->open(r.x + 300 < ui.w ? r.x : r.x + r.w, r.y + r.h + 4);
    if (!words && ui.hot == id) ui_tooltip(r, d->label);
    ui_fill(r, d->on ? theme.accent_soft : ui_mix(theme.hover, theme.active, h), 9);
    u32 fg = d->on ? theme.accent : ui_mix(theme.muted, theme.text, 0.5f + h / 2);
    ui_icon(r_left(&r, 32), d->icon, 17, fg);
    ui_icon(r_right(&r, words ? 28 : 20), ICON_DOWN, words ? 14 : 11, fg);
    if (words) ui_text(r, d->label, FONT_BODY, fg, UI_LEFT);
}

static void view_buttons(R r) {
    static const char *const icons[] = {ICON_COVERS, ICON_CONTENTS};
    const char *tips[] = {T(VIEW_COVERS), T(VIEW_LIST)};
    ui_fill(r, theme.hover, 9);
    for (int i = 0; i < 2; i++) {
        if (!ui_icon_button(ui_id("lib.view", i), r_inset(r_make(r.x + r.w / 2 * (float)i, r.y, r.w / 2, r.h), 3, 3), icons[i], tips[i], lib.list == i) || lib.list == i) continue;
        lib.reveal = lib.first;
        lib.list = i;
        setting_set_num("library.list", i);
    }
}

void library_tools_draw(R row) {
    ShelfFilter f = library_filter();
    Drop v[4];
    int n = 0, reversed, sort = library_sort(&reversed);
    if (has_collections()) {
        const Collection *c = f.in > 0 ? collection_find(f.in) : NULL;
        v[n++] = (Drop){ICON_COLLECTION, c ? c->name : f.in ? T(COLLECTIONS_NONE) : T(COLLECTIONS_ALL), f.in != 0, collections_menu};
    }
    if (has_states()) v[n++] = (Drop){f.favorite ? ICON_STAR : ICON_BOOK, f.favorite && !f.state ? T(SHELF_FAVORITES_NAME) : state_name(f.state), f.state || f.favorite, states_menu};
    if (has_tags()) v[n++] = (Drop){ICON_TAG, f.tag[0] ? f.tag : T(TAGS_ALL), f.tag[0] != 0, tags_open};
    v[n++] = (Drop){ICON_FILTER, f.type[0] ? f.type : T(TYPES_ALL), f.type[0] != 0, types_open};

    int up = sort_ascending((ShelfSort)sort, reversed), clear = library_filtered();
    Drop by = {ICON_CONTENTS, sort_name(sort), 0, sort_menu};
    float full = drop_width(&by, 1) + 44 + 90 + (clear ? 40 : 0);
    for (int i = 0; i < n; i++) full += drop_width(&v[i], 1) + 6;
    int words = full < row.w;

    view_buttons(r_right(&row, 78));
    r_right(&row, 10);
    for (int i = n - 1; i >= 0; i--) {
        drop(i, &v[i], r_right(&row, drop_width(&v[i], words)), words);
        r_right(&row, 6);
    }
    if (clear && ui_icon_button(ui_id("lib.clear", 0), r_right(&row, 34), ICON_CLOSE, T(TYPES_SHOW_ALL), 0)) library_filter_clear();

    by.icon = up ? ICON_ASCENDING : ICON_DESCENDING;
    if (sort >= 0) { /* the arrow turns it round, the name chooses another */
        if (ui_icon_button(ui_id("lib.turn", 0), r_left(&row, 36), by.icon, up ? T(ASCENDING) : T(DESCENDING), 0)) library_sort_by((ShelfSort)sort);
        r_left(&row, 4);
    }
    by.icon = ICON_CLOCK;
    float h, w = K_MIN(ui_text_width(by.label, FONT_BODY) + 44, row.w);
    R r = r_left(&row, w);
    if (ui_click(ui_id("lib.sort", 0), r, &h)) sort_menu(r.x, r.y + r.h + 4);
    if (ui.hot == ui_id("lib.sort", 0)) ui_tooltip(r, T(SORT_BY));
    ui_fill(r, ui_mix(theme.hover, theme.active, h), 9);
    ui_icon(r_right(&r, 28), ICON_DOWN, 14, theme.muted);
    r_left(&r, 12);
    ui_text(r, by.label, FONT_BODY, ui_mix(theme.muted, theme.text, 0.5f + h / 2), UI_LEFT);
}