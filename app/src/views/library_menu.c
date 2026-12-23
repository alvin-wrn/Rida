/* What can be done with the documents of the library: menus, and the bar of the chosen ones. */
#include "core/i18n.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/bin.h"
#include "library/collections.h"
#include "library/fileops.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/library_parts.h"
#include "views/views.h"

#include <stdint.h>
#include <stdio.h>

enum { M_READ = 1, M_DETAILS, M_FAVORITE, M_FINISHED, M_COLLECT, M_LEAVE, M_RENAME, M_MOVE, M_FOLDER, M_PICK, M_DELETE, M_RESTORE, M_ERASE, M_ALL, M_OPEN, M_ADD_FOLDER, M_NEW, M_EMPTY };

static Book **on; /* what the open menu is about */
static int non;
static float at_x, at_y;

/* ---- the chosen ones ---- */

Book *const *library_picked(int *n) {
    static Book **v;
    static int cap;
    *n = 0;
    for (int i = 0; i < lib.count; i++)
        if (lib.v[i]->book->picked) K_PUSH(v, *n, cap, lib.v[i]->book);
    return v;
}

void library_pick_none(void) {
    for (int i = 0; i < books_count(); i++) books_at(i)->picked = 0;
}

static void about(Book *const *v, int n) {
    Book **copy = k_alloc((size_t)K_MAX(n, 1) * sizeof(Book *));
    memcpy(copy, v, (size_t)n * sizeof(Book *));
    k_free(on);
    on = copy;
    non = n;
}

/* ---- collections ---- */

static void put_new(const char *name, void *user) {
    char s[200];
    (void)user;
    int id = collection_named(name);
    for (int i = 0; i < non; i++) book_put(on[i], id, 1);
    if (non) ui_toast(tr_fill(s, sizeof(s), T(COLLECTION_ADDED), collection_find(id)->name, NULL));
    library_pick_none();
}

void library_new_collection(void) {
    non = 0;
    ui_ask_text(T(COLLECTION_NEW), T(CREATE), "", put_new, NULL);
}

static void collect_chosen(int id, void *user) {
    char s[200];
    (void)user;
    if (id == M_NEW) {
        ui_ask_text(T(COLLECTION_NEW), T(CREATE), "", put_new, NULL);
        return;
    }
    id -= SHELF_COLLECTION;
    int all = 1;
    for (int i = 0; i < non; i++) all &= book_in(on[i], id);
    for (int i = 0; i < non; i++) book_put(on[i], id, !all);
    const Collection *c = collection_find(id);
    if (c) ui_toast(tr_fill(s, sizeof(s), all ? T(COLLECTION_LEFT) : T(COLLECTION_ADDED), c->name, NULL));
    library_pick_none();
}

static void collect_menu(void) {
    UiMenuItem v[60];
    int n = 0;
    memset(v, 0, sizeof(v));
    for (int i = 0; i < collections_count() && n < 58; i++, n++) {
        const Collection *c = collections_at(i);
        v[n].id = SHELF_COLLECTION + c->id, v[n].icon = ICON_COLLECTION, v[n].label = c->name;
        v[n].checked = 1;
        for (int k = 0; k < non; k++) v[n].checked &= book_in(on[k], c->id);
    }
    v[n].id = M_NEW, v[n].icon = ICON_COLLECTION_ADD, v[n].label = T(COLLECTION_NEW), v[n].gap = 1;
    ui_menu(at_x, at_y, v, n + 1, collect_chosen, NULL);
}

static void renamed(const char *name, void *user) {
    if (!collection_rename((int)(intptr_t)user, name)) ui_toast(T(COLLECTION_TAKEN));
}

static void removed(const char *none, void *user) {
    int id = (int)(intptr_t)user;
    (void)none;
    collection_remove(id);
    if (lib.section == SHELF_COLLECTION + id) library_go(SHELF_ALL);
}

static void collection_chosen(int id, void *user) {
    char s[300];
    const Collection *c = collection_find((int)(intptr_t)user);
    if (!c) return;
    if (id == M_RENAME) ui_ask_text(T(COLLECTION_RENAME), T(RENAME), c->name, renamed, user);
    else ui_ask(tr_fill(s, sizeof(s), T(COLLECTION_DELETE_ASK), c->name, NULL), T(COLLECTION_DELETE_HINT), T(DELETE_IT), 1, removed, user);
}

void library_collection_menu(int id) {
    const UiMenuItem v[] = {{ICON_EDIT, T(RENAME), NULL, M_RENAME, 0, 0, 0}, {ICON_TRASH, T(COLLECTION_DELETE), NULL, M_DELETE, 0, 1, 0}};
    ui_menu(ui.mx, ui.my, v, 2, collection_chosen, (void *)(intptr_t)id);
}

/* ---- documents ---- */

static void name_given(const char *name, void *user) { book_rename(user, name); }

static void rename_one(Book *b) {
    char *u = k_wide_to_utf8(path_file_name(b->path)), *dot = strrchr(u, '.');
    if (dot && dot != u) *dot = 0;
    ui_ask_text(T(RENAME), T(RENAME), u, name_given, b);
    k_free(u);
}

static void act(int id) {
    int all = 1;
    if (!non) return;
    switch (id) {
    case M_READ: app_open_document(on[0]->path); break;
    case M_DETAILS: app_show_book(on[0]); break;
    case M_FAVORITE:
        for (int i = 0; i < non; i++) all &= on[i]->favorite != 0;
        for (int i = 0; i < non; i++) on[i]->favorite = !all;
        books_changed();
        break;
    case M_FINISHED:
        for (int i = 0; i < non; i++) all &= on[i]->finished != 0;
        for (int i = 0; i < non; i++) on[i]->finished = all ? 0 : on[i]->finished ? on[i]->finished : time_now();
        books_changed();
        break;
    case M_COLLECT: collect_menu(); break;
    case M_LEAVE:
        for (int i = 0; i < non; i++) book_put(on[i], lib.section - SHELF_COLLECTION, 0);
        library_pick_none();
        break;
    case M_RENAME: rename_one(on[0]); break;
    case M_MOVE:
        moving_set(on, non);
        library_pick_none();
        app_browse(BROWSE_MOVE);
        break;
    case M_FOLDER: show_in_folder(on[0]->path); break;
    case M_PICK: on[0]->picked = !on[0]->picked; break;
    case M_DELETE: books_delete(on, non); break;
    case M_RESTORE:
        books_restore(on, non);
        library_pick_none();
        break;
    case M_ERASE: books_erase(on, non); break;
    }
}

static void document_chosen(int id, void *user) {
    (void)user;
    act(id);
}

void library_menu(Book *b, float x, float y) {
    UiMenuItem v[16];
    int n = 0, picks, fav = 1, fin = 1;
    char s[80], k[16];
    Book *const *p = library_picked(&picks);
    memset(v, 0, sizeof(v));
#define ITEM(i, pic, text, key) (v[n].id = (i), v[n].icon = (pic), v[n].label = (text), v[n].keys = (key), &v[n++])
    if (b->picked) about(p, picks);
    else library_pick_none(), about(&b, 1);
    at_x = x, at_y = y;
    snprintf(k, sizeof(k), "%d", non);
    for (int i = 0; i < non; i++) fav &= on[i]->favorite != 0, fin &= on[i]->finished != 0;
    if (b->trashed) {
        ITEM(M_RESTORE, ICON_RETURN, T(TRASH_RESTORE), NULL);
        if (non == 1) ITEM(M_FOLDER, ICON_FOLDER, T(SHOW_FOLDER), NULL);
        ITEM(M_ERASE, ICON_TRASH, T(DELETE_FOREVER_YES), T(KEY_DELETE))->danger = 1;
        v[n - 1].gap = 1;
        ui_menu(x, y, v, n, document_chosen, NULL);
        return;
    }
    if (non == 1) {
        ITEM(M_READ, ICON_BOOK, b->progress > 0 && !b->finished ? T(CONTINUE_READING) : T(READ), NULL);
        ITEM(M_DETAILS, ICON_INFO, T(DETAILS), NULL);
    }
    ITEM(M_FAVORITE, ICON_STAR, T(FAVORITE), NULL)->checked = fav;
    v[n - 1].gap = non == 1;
    ITEM(M_FINISHED, ICON_DONE, T(FINISHED_MARK), NULL)->checked = fin;
    ITEM(M_COLLECT, ICON_COLLECTION_ADD, T(COLLECTION_ADD), NULL);
    if (lib.section >= SHELF_COLLECTION) ITEM(M_LEAVE, ICON_MINUS, T(COLLECTION_REMOVE), NULL);
    if (non == 1) ITEM(M_RENAME, ICON_EDIT, T(RENAME), "F2")->gap = 1;
    ITEM(M_MOVE, ICON_MOVE, T(MOVE), NULL)->gap = non > 1;
    if (non == 1) ITEM(M_FOLDER, ICON_FOLDER, T(SHOW_FOLDER), NULL);
    if (non == 1) ITEM(M_PICK, ICON_SELECT, T(SELECT), NULL)->gap = 1;
    ITEM(M_DELETE, ICON_TRASH, non == 1 ? T(DELETE_IT) : tr_fill(s, sizeof(s), T(DELETE_THESE), k, NULL), T(KEY_DELETE))->danger = 1;
    v[n - 1].gap = non > 1;
    ui_menu(x, y, v, n, document_chosen, NULL);
}

static Book *const *targets(int *n) {
    static Book *one;
    Book *const *v = library_picked(n);
    if (*n || !lib.by_keys || lib.cursor < 0 || lib.cursor >= lib.count) return v;
    one = lib.v[lib.cursor]->book;
    *n = 1;
    return &one;
}

void library_delete_key(void) {
    int n;
    Book *const *v = targets(&n);
    if (lib.section == SHELF_TRASH) books_erase(v, n);
    else books_delete(v, n);
}

void library_rename_key(void) {
    int n;
    Book *const *v = targets(&n);
    if (n == 1 && lib.section != SHELF_TRASH) rename_one(v[0]);
}

void library_collect(Book *b, float x, float y) {
    about(&b, 1);
    at_x = x, at_y = y;
    collect_menu();
}

/* ---- the rest of the menus ---- */

static void empty_chosen(int id, void *user) {
    (void)user;
    if (id == M_ALL) for (int i = 0; i < lib.count; i++) lib.v[i]->book->picked = 1;
    else if (id == M_OPEN) app_browse(BROWSE_DOCUMENT);
    else if (id == M_ADD_FOLDER) app_browse(BROWSE_LIBRARY);
    else if (id == M_EMPTY) trash_empty();
    else library_new_collection();
}

void library_empty_menu(void) {
    const UiMenuItem v[] = {{ICON_SELECT, T(SELECT_ALL), "Ctrl+A", M_ALL, 0, 0, 0},
                            {ICON_COLLECTION_ADD, T(COLLECTION_NEW), NULL, M_NEW, 0, 0, 0},
                            {ICON_FILE, T(OPEN_FILE), "Ctrl+O", M_OPEN, 0, 0, 1},
                            {ICON_FOLDER, T(ADD_FOLDER), NULL, M_ADD_FOLDER, 0, 0, 0}};
    ui_menu(ui.mx, ui.my, v, 4, empty_chosen, NULL);
}

void library_trash_menu(void) {
    const UiMenuItem v[] = {{ICON_TRASH, T(TRASH_EMPTY), NULL, M_EMPTY, 0, 1, 0}};
    if (trash_count()) ui_menu(ui.mx, ui.my, v, 1, empty_chosen, NULL);
}

static ShelfType types[32];

static void type_chosen(int id, void *user) {
    (void)user;
    k_strlcpy(lib.type, id > 1 ? types[id - 2].name : "", sizeof(lib.type));
    setting_set("library.type", lib.type[0] ? lib.type : NULL);
    lib.scroll.y = lib.scroll.target = 0;
    library_pick_none();
}

void library_types_menu(float x, float y) {
    UiMenuItem v[33];
    char counts[33][16];
    int n = shelf_types(lib.section, types, 32), all = 0;
    memset(v, 0, sizeof(v));
    for (int i = 0; i < n; i++) {
        all += types[i].count;
        snprintf(counts[i + 1], sizeof(counts[0]), "%d", types[i].count);
        v[i + 1].id = i + 2, v[i + 1].icon = ICON_FILE, v[i + 1].label = types[i].name, v[i + 1].keys = counts[i + 1];
        v[i + 1].checked = !strcmp(types[i].name, lib.type);
    }
    snprintf(counts[0], sizeof(counts[0]), "%d", all);
    v[0].id = 1, v[0].icon = ICON_LIBRARY, v[0].label = T(TYPES_ALL), v[0].keys = counts[0], v[0].checked = !lib.type[0];
    ui_menu(x, y, v, n + 1, type_chosen, NULL);
}

/* ---- the bar ---- */

static const char *bar_text(char *s, size_t size, int n) {
    char k[16];
    snprintf(k, sizeof(k), "%d", n);
    return n == 1 ? T(SELECTED_ONE) : tr_fill(s, size, T(SELECTED), k, NULL);
}

R library_bar_place(R r, int n) {
    char s[80];
    float w = ui_text_width(bar_text(s, sizeof(s), n), FONT_STRONG) + 56 + 40 * (float)(lib.section == SHELF_TRASH ? 3 : 6);
    return r_make(r.x + (r.w - w) / 2, r.y + r.h - 66, w, 48);
}

void library_bar_draw(R r) {
    int n, run = 0;
    char s[80];
    Book *const *v = library_picked(&n);
    float show = ui_anim(ui_id("lib.bar", 0), n ? 1.0f : 0.0f, 18);
    if (show <= 0.01f || !n) return;
    int bin = lib.section == SHELF_TRASH;
    R b = library_bar_place(r, n);
    b.y += (1 - show) * 60;
    ui_shadow(b, 13, 20, 0.45f);
    ui_fill(b, theme.raised, 13);
    if (r_has(b, ui.mx, ui.my)) ui.hot = ui_id("lib.bar", 1);
    R in = r_inset(b, 6, 6);
    ui_text(r_left(&in, b.w - 40 * (float)(bin ? 3 : 6) - 22), bar_text(s, sizeof(s), n), FONT_STRONG, theme.text, UI_CENTER);
#define BUTTON(id, icon, tip) if (ui_icon_button(ui_id("lib.bar.b", id), r_inset(r_left(&in, 40), 2, 0), icon, tip, 0)) run = id
    if (bin) {
        BUTTON(M_RESTORE, ICON_RETURN, T(TRASH_RESTORE));
        BUTTON(M_ERASE, ICON_TRASH, T(DELETE_FOREVER_YES));
    } else {
        BUTTON(M_FAVORITE, ICON_STAR, T(FAVORITE));
        BUTTON(M_FINISHED, ICON_DONE, T(FINISHED_MARK));
        BUTTON(M_COLLECT, ICON_COLLECTION_ADD, T(COLLECTION_ADD));
        BUTTON(M_MOVE, ICON_MOVE, T(MOVE));
        BUTTON(M_DELETE, ICON_TRASH, T(DELETE_IT));
    }
    r_left(&in, 8);
    BUTTON(-1, ICON_CLOSE, T(SELECT_NONE));
    if (run < 0) library_pick_none();
    if (run <= 0) return;
    about(v, n);
    at_x = ui.mx, at_y = b.y - 6;
    act(run);
}
