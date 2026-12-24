/*
 * Our own file browser: the path on top, places on the left, the folder in the
 * middle and, on the right, what there is inside. It opens documents and fonts,
 * chooses where to move a file, and decides what the library may look into.
 */
#include "addons/place.h"
#include "core/fonts.h"
#include "core/i18n.h"
#include "core/paths.h"
#include "library/fileops.h"
#include "library/roots.h"
#include "ui/icon.h"
#include "views/browser_state.h"

#define ROW 38.0f
#define TRAIL 64

static BrowseMode mode;
static wchar_t *dir, *chosen;      /* where we are; the selected entry */
static wchar_t *trail[TRAIL];      /* history, for going back and forward */
static int ntrail, at;
static Listing *shown, *places;
static int loading;
static double typed;               /* a search waits for the typing to stop */
static char query[96], typing[600]; /* typing: the path, while it is edited */
static int editing;
static EntryOrder order;
static int reversed;
static UiScroll scroll, places_scroll;

static int choosing(void) { return mode == BROWSE_LIBRARY || mode == BROWSE_MOVE || mode == BROWSE_PLACE; }

const char *entry_icon(EntryKind k) { return k == ENTRY_DRIVE ? ICON_DRIVE : k == ENTRY_FILE ? ICON_FILE : ICON_FOLDER; }

static void choose(const wchar_t *p) {
    wchar_t *copy = p ? path_dup(p) : NULL; /* it may be the one being replaced */
    k_free(chosen);
    chosen = copy;
}

static void load(void) {
    loading = 1;
    typed = 0;
    listing_ask(dir, query, mode);
}

static void show(const wchar_t *to) {
    wchar_t *copy = to ? path_dup(to) : NULL;
    k_free(dir);
    dir = copy;
    choose(NULL);
    query[0] = 0;
    editing = 0;
    scroll.y = scroll.target = 0;
    load();
}

static void go(const wchar_t *to) {
    while (ntrail > at + 1) k_free(trail[--ntrail]);
    if (ntrail == TRAIL) {
        k_free(trail[0]);
        memmove(trail, trail + 1, sizeof(trail[0]) * (TRAIL - 1));
        ntrail--;
    }
    trail[ntrail] = to ? path_dup(to) : NULL;
    at = ntrail++;
    show(trail[at]);
}

static void step(int by) {
    if (at + by < 0 || at + by >= ntrail) return;
    at += by;
    show(trail[at]);
}

static void up(void) {
    if (!dir) return;
    wchar_t *parent = path_parent(dir), *from = path_dup(dir);
    go(parent);
    choose(from); /* so that one sees where one was */
    k_free(from);
    k_free(parent);
}

void browser_listed(Listing *l) {
    if (!l->dir && !places) {
        places = l;
        if (dir) return; /* only asked for the left side */
        l = k_alloc(sizeof(*l)); /* the middle shows the same */
        l->mode = mode;
        for (int i = 0; i < places->n; i++) {
            Entry e = places->v[i];
            e.name = k_strdup(e.name);
            e.path = path_dup(e.path);
            K_PUSH(l->v, l->n, l->cap, e);
        }
    }
    listing_free(shown);
    shown = l;
    loading = 0;
    listing_sort(l, order, reversed);
}

void browser_start(BrowseMode m) {
    mode = m;
    while (ntrail) k_free(trail[--ntrail]);
    at = -1;
    listing_free(places); /* a drive may have been plugged in */
    places = NULL;
    wchar_t *from = m == BROWSE_MOVE && moving_first() ? path_parent(moving_first()->path) : NULL;
    go(from);
    k_free(from);
}

static void leave(void) {
    peek_stop();
    app_browse_end();
}

static void open_entry(const Entry *e) {
    if (e->kind != ENTRY_FILE) {
        go(e->path);
    } else if (mode == BROWSE_FONT) {
        font_install(e->path);
        leave();
    } else if (mode == BROWSE_DOCUMENT) {
        peek_stop();
        app_open_document(e->path);
    }
}

/* ---- the path ---- */

static void path_bar(R r) {
    u32 id = ui_id("br.path", 0);
    if (editing) {
        if (editing == 1) ui_focus(id), editing = 2;
        ui_text_field(id, r, typing, sizeof(typing), "", NULL);
        if (ui_key(VK_RETURN, 0)) {
            wchar_t *w = k_utf8_to_wide(typing);
            size_t n = wcslen(w);
            while (n > 3 && w[n - 1] == L'\\') w[--n] = 0;
            go(*w ? w : NULL);
            k_free(w);
        } else if (ui_key(VK_ESCAPE, 0) || ui.focus != id) {
            editing = 0;
        }
        return;
    }
    float h;
    const wchar_t *target = NULL;
    wchar_t part[1024];
    int home = 0;
    /* the crumbs are on top of the bar and take the click first */
    char *p = dir ? k_wide_to_utf8(dir) : k_strdup("");
    int ends[TRAIL], n = 0;
    for (int i = 0; p[i] && n < TRAIL; i++)
        if (p[i + 1] == '\\' || !p[i + 1]) {
            if (p[i] == '\\') continue;
            ends[n++] = i + 1;
        }
    float room = r.w - 24 - 34, w = 0;
    int first = n; /* the last ones that fit */
    while (first > 0) {
        int a = first > 1 ? ends[first - 2] + 1 : 0;
        float one = ui_text_width_n(p + a, (size_t)(ends[first - 1] - a), FONT_BODY) + 32;
        if (w + one > room && first < n) break;
        w += one;
        first--;
    }
    R in = r_inset(r, 6, 4);
    R crumbs[TRAIL + 1];
    crumbs[TRAIL] = r_left(&in, 34);
    float end = in.x;
    for (int i = first; i < n; i++) {
        int a = i ? ends[i - 1] + 1 : 0;
        in = r_make(end, r.y + 4, r.x + r.w - 6 - end, r.h - 8);
        crumbs[i] = r_left(&in, K_MIN(ui_text_width_n(p + a, (size_t)(ends[i] - a), FONT_BODY) + 32, in.w));
        end = crumbs[i].x + crumbs[i].w;
    }
    int over = r_has(crumbs[TRAIL], ui.mx, ui.my) || (n > first && ui.mx < end && r_has(r, ui.mx, ui.my));
    ui.blocked += over;
    int edit = ui_click(id, r, &h);
    ui.blocked -= over;
    if (ui.hot == id) ui.cursor = UI_CURSOR_TEXT, ui_tooltip(r, T(BROWSE_TYPE));
    ui_fill(r, ui_mix(theme.surface, theme.raised, h), 10);
    float hh;
    if (ui_click(ui_id("br.home", 0), crumbs[TRAIL], &hh)) home = 1;
    ui_fill(crumbs[TRAIL], ui_alpha(theme.hover, hh), 7);
    ui_icon(crumbs[TRAIL], ICON_COMPUTER, 17, dir ? theme.muted : theme.accent);
    if (!n) ui_text(r_make(r.x + 46, r.y, r.w - 50, r.h), T(THIS_PC), FONT_BODY, theme.text, UI_LEFT);
    for (int i = first; i < n; i++) {
        int a = i ? ends[i - 1] + 1 : 0;
        char *name = k_strndup(p + a, (size_t)(ends[i] - a));
        R c = crumbs[i];
        if (ui_click(ui_id("br.crumb", i), c, &hh)) {
            char *full = k_strndup(p, (size_t)ends[i]);
            wchar_t *wide = k_utf8_to_wide(full);
            swprintf(part, K_COUNT(part), L"%ls%ls", wide, i ? L"" : L"\\"); /* "C:" alone is something else */
            target = part;
            k_free(wide);
            k_free(full);
        }
        ui_fill(c, ui_alpha(theme.hover, hh), 7);
        ui_icon(r_left(&c, 18), ICON_FORWARD, 12, theme.muted);
        ui_text(r_inset(c, 4, 0), name, i == n - 1 ? FONT_STRONG : FONT_BODY, i == n - 1 ? theme.text : ui_mix(theme.muted, theme.text, hh), UI_LEFT);
        k_free(name);
    }
    if (edit || ui_key('L', 1)) {
        k_strlcpy(typing, p, sizeof(typing));
        editing = 1;
        ui_redraw();
    }
    k_free(p);
    if (home) go(NULL);
    else if (target) go(target);
}

/* ---- left side ---- */

static void side(R r) {
    const char *title = mode == BROWSE_LIBRARY ? T(FOLDERS) : mode == BROWSE_MOVE ? T(BROWSE_FOLDER) : mode == BROWSE_PLACE ? T(ADDONS) : mode == BROWSE_FONT ? T(FONT_INSTALL) : T(BROWSE_FILE);
    u32 id = ui_id("br.places", 0);
    ui_text(r_inset(r_top(&r, 44), 10, 0), title, FONT_HEADING, theme.text, UI_LEFT);
    r_top(&r, 8);
    ui_scroll_begin(id, r, &places_scroll);
    const wchar_t *target = NULL;
    /* the longest one that contains where we are */
    int here = -1;
    for (int i = 0; places && dir && i < places->n; i++)
        if (path_inside(dir, places->v[i].path) && (here < 0 || wcslen(places->v[i].path) > wcslen(places->v[here].path))) here = i;
    float y = r.y - places_scroll.y, start = y;
    for (int i = 0; places && i < places->n; i++) {
        const Entry *e = &places->v[i];
        float h;
        if (i && e->kind == ENTRY_DRIVE && places->v[i - 1].kind != ENTRY_DRIVE) y += 12;
        R row = r_make(r.x, y, r.w - 8, 36);
        if (ui_click(ui_id("br.place", i), row, &h)) target = e->path;
        ui_fill(row, i == here ? theme.accent_soft : ui_alpha(theme.hover, h), 9);
        u32 fg = i == here ? theme.accent : ui_mix(theme.muted, theme.text, h);
        ui_icon(r_left(&row, 38), entry_icon(e->kind), 18, fg);
        ui_text(row, e->name, FONT_BODY, fg, UI_LEFT);
        y += 38;
    }
    ui_scroll_end(id, r, &places_scroll, y - start + 10);
    if (target) go(target);
}

/* ---- the middle ---- */

static void column(R r, const char *name, EntryOrder o, UiAlign align) {
    float h;
    if (ui_click(ui_id("br.column", o), r, &h)) {
        reversed = order == o && !reversed;
        order = o;
        listing_sort(shown, order, reversed);
    }
    u32 fg = order == o ? theme.accent : ui_mix(theme.muted, theme.text, h);
    float w = ui_text_width(name, FONT_SMALL);
    ui_text(r, name, FONT_SMALL, fg, align);
    if (order == o) ui_icon(r_make(align == UI_RIGHT ? r.x + r.w - w - 20 : r.x + w + 4, r.y, 14, r.h), (o == ORDER_NAME) != reversed ? ICON_UP : ICON_DOWN, 11, fg);
}

static int picked(void) {
    for (int i = 0; shown && chosen && i < shown->n; i++)
        if (!wcscmp(shown->v[i].path, chosen)) return i;
    return -1;
}

static void entries(R r) {
    u32 id = ui_id("br.scroll", 0);
    int wide = r.w > 460, sel = picked(), open = -1;
    if (dir) {
        R head = r_inset(r_top(&r, 28), 12, 0);
        head.w -= 10;
        if (wide) column(r_right(&head, 84), T(SORT_SIZE_NAME), ORDER_SIZE, UI_RIGHT);
        if (wide) column(r_right(&head, 104), T(BROWSE_MODIFIED), ORDER_DATE, UI_RIGHT);
        column(head, T(BROWSE_NAME), ORDER_NAME, UI_LEFT);
    }
    if (!shown || (loading && !shown->n)) {
        if (loading) ui_spinner(r, theme.accent);
        return;
    }
    if (!shown->n) {
        ui_text(r_center(r, r.w - 20, 40), shown->failed ? T(BROWSE_FAILED) : shown->query[0] ? T(FIND_NONE) : T(BROWSE_EMPTY), FONT_BODY, theme.muted, UI_CENTER);
        return;
    }
    int keys = !ui_keys_taken() || ui.focus == ui_id("br.find", 0), move = 0;
    if (keys) {
        if (ui_key(VK_DOWN, 0)) move = 1;
        else if (ui_key(VK_UP, 0)) move = -1;
        else if (ui_key(VK_NEXT, 0)) move = K_MAX((int)(r.h / ROW) - 1, 1);
        else if (ui_key(VK_PRIOR, 0)) move = -K_MAX((int)(r.h / ROW) - 1, 1);
        if (sel >= 0 && ui_key(VK_RETURN, 0)) open = sel;
    }
    if (move) {
        sel = sel < 0 ? 0 : K_CLAMP(sel + move, 0, shown->n - 1);
        choose(shown->v[sel].path);
        float y = (float)sel * ROW;
        if (y < scroll.target) scroll.target = y;
        if (y + ROW > scroll.target + r.h) scroll.target = y + ROW - r.h;
    }
    ui_scroll_begin(id, r, &scroll);
    for (int i = K_MAX((int)(scroll.y / ROW), 0); i < shown->n; i++) {
        const Entry *e = &shown->v[i];
        R row = r_make(r.x, r.y + (float)i * ROW - scroll.y, r.w - 10, ROW - 2);
        float h;
        char s[32];
        if (row.y > r.y + r.h) break;
        int usable = !choosing() || e->kind != ENTRY_FILE; /* files are only there to be seen */
        if (ui_click(ui_id("br.item", i), row, &h)) {
            if (e->kind == ENTRY_FILE) {
                if (sel == i && ui.clicks > 1) open = i;
                choose(e->path);
            } else if (ui.clicks < 2) { /* the second of a double click would enter what is there now */
                open = i;
            }
        }
        ui_fill(row, i == sel ? theme.accent_soft : ui_alpha(theme.hover, h), 9);
        R in = r_inset(row, 12, 0);
        u32 fg = usable ? theme.text : theme.muted;
        ui_icon(r_left(&in, 26), entry_icon(e->kind), 19, e->kind == ENTRY_FILE ? theme.muted : theme.accent);
        r_left(&in, 8);
        if (wide && e->kind == ENTRY_DRIVE && e->size) {
            size_text((u64)((double)e->size * (1 - e->used)), s, sizeof(s));
            char t[96];
            ui_text(r_right(&in, 130), tr_fill(t, sizeof(t), T(BROWSE_FREE), s, NULL), FONT_SMALL, theme.muted, UI_RIGHT);
            r_right(&in, 12);
            ui_progress(r_center(r_right(&in, 110), 110, 5), (float)e->used);
        } else if (wide && dir) {
            size_text(e->size, s, sizeof(s));
            R c = r_right(&in, 84);
            if (e->kind == ENTRY_FILE) ui_text(c, s, FONT_SMALL, theme.muted, UI_RIGHT);
            date_text(e->modified / 10000000 - 11644473600u, s, sizeof(s));
            ui_text(r_right(&in, 104), s, FONT_SMALL, theme.muted, UI_RIGHT);
        }
        if (mode == BROWSE_LIBRARY && e->kind != ENTRY_FILE) { /* what the library already does with it */
            int out = roots_excluded(e->path), yes = !out && roots_included(e->path);
            if (out || yes) ui_icon(r_right(&in, 26), out ? ICON_BLOCKED : ICON_DONE, 17, out ? theme.danger : theme.accent);
        }
        if (e->where) {
            float w = K_MIN(ui_text_width(e->name, FONT_BODY) + 12, in.w * 0.65f);
            ui_text(r_left(&in, w), e->name, FONT_BODY, fg, UI_LEFT);
            ui_text(in, e->where, FONT_SMALL, theme.muted, UI_LEFT);
        } else {
            ui_text(in, e->name, FONT_BODY, fg, UI_LEFT);
        }
    }
    ui_scroll_end(id, r, &scroll, (float)shown->n * ROW + 12);
    if (open >= 0) {
        Entry e = shown->v[open]; /* the listing may go while it opens */
        e.path = path_dup(e.path);
        open_entry(&e);
        k_free(e.path);
    }
}

/* ---- what to do with it ---- */

static void library_buttons(R r, const wchar_t *folder) {
    if (ui_button(ui_id("br.done", 0), r_right(&r, ui_button_width(T(DONE))), T(DONE), BTN_PRIMARY, 1)) {
        leave();
        return;
    }
    r_right(&r, 8);
    if (!folder) {
        int on = roots_whole();
        const char *s = on ? T(WHOLE_PC_STOP) : T(WHOLE_PC_ADD);
        if (ui_button(ui_id("br.whole", 0), r_right(&r, ui_button_width(s)), s, BTN_NORMAL, 1)) {
            roots_set_whole(!on);
            library_roots_changed();
        }
        r_right(&r, 14);
        ui_text(r, on ? T(WHOLE_PC_ON) : T(BROWSE_PICK), FONT_BODY, on ? theme.accent : theme.muted, UI_LEFT);
        return;
    }
    int in = roots_find(ROOT_IN, folder), out = roots_find(ROOT_OUT, folder), changed = 0;
    int excluded = roots_excluded(folder), included = roots_included(folder);
    const char *s = out >= 0 ? T(BROWSE_OUT_STOP) : T(BROWSE_OUT);
    if (out >= 0 || !excluded) {
        if (ui_button(ui_id("br.out", 0), r_right(&r, ui_button_width(s)), s, BTN_NORMAL, 1)) {
            if (out >= 0) roots_remove(ROOT_OUT, out);
            else roots_add(ROOT_OUT, folder);
            changed = 1;
        }
        r_right(&r, 8);
    }
    s = in >= 0 ? T(BROWSE_IN_STOP) : T(BROWSE_IN);
    if (in >= 0 || (!included && !excluded)) {
        if (ui_button(ui_id("br.in", 0), r_right(&r, ui_button_width(s)), s, BTN_NORMAL, 1)) {
            if (in >= 0) roots_remove(ROOT_IN, in);
            else roots_add(ROOT_IN, folder);
            changed = 1;
        }
        r_right(&r, 8);
    }
    r_right(&r, 6);
    if (excluded || included) ui_icon(r_left(&r, 26), excluded ? ICON_BLOCKED : ICON_DONE, 18, excluded ? theme.danger : theme.accent);
    ui_text(r, excluded ? (out >= 0 ? T(BROWSE_IS_OUT) : T(BROWSE_INSIDE_OUT)) : included ? T(BROWSE_IS_IN) : T(BROWSE_NOT_IN), FONT_BODY, theme.muted, UI_LEFT);
    if (changed) library_roots_changed();
}

static void buttons(R r, const wchar_t *folder, const Entry *file) {
    if (mode == BROWSE_LIBRARY) {
        library_buttons(r, folder);
        return;
    }
    if (mode == BROWSE_MOVE) {
        if (ui_button(ui_id("br.move", 0), r_right(&r, ui_button_width(T(MOVE_HERE))), T(MOVE_HERE), BTN_PRIMARY, folder != NULL)) {
            moving_go(folder);
            leave();
            return;
        }
    } else if (mode == BROWSE_PLACE) {
        if (ui_button(ui_id("br.place", 0), r_right(&r, ui_button_width(T(PLACE_USE))), T(PLACE_USE), BTN_PRIMARY, folder != NULL)) {
            place_change(folder);
            leave();
            return;
        }
    } else if (ui_button(ui_id("br.open", 0), r_right(&r, ui_button_width(T(OPEN))), T(OPEN), BTN_PRIMARY, file != NULL)) {
        open_entry(file);
        return;
    }
    r_right(&r, 8);
    if (ui_button(ui_id("br.cancel", 0), r_right(&r, ui_button_width(T(CANCEL))), T(CANCEL), BTN_QUIET, 1)) {
        leave();
        return;
    }
    if (folder && mode != BROWSE_DOCUMENT && mode != BROWSE_FONT) {
        char *u = k_wide_to_utf8(folder);
        ui_icon(r_left(&r, 28), ICON_FOLDER, 18, theme.accent);
        ui_text(r_inset(r, 6, 0), u, FONT_BODY, theme.muted, UI_LEFT);
        k_free(u);
    }
}

void browser_draw(R r) {
    if (!places && dir && !loading) listing_ask(NULL, "", mode); /* the left side, once the middle is there */
    R nav = r_inset(r_left(&r, r.w > 760 ? 216 : 170), 12, 14);
    side(nav);
    r = r_inset(r, 10, 14);
    R bar = r_top(&r, 38);
    if (ui_icon_button(ui_id("br.back", 0), r_left(&bar, 34), ICON_BACK, T(BACK), 0) || (!ui_keys_taken() && ui_key(VK_LEFT, 4))) {
        if (at > 0) {
            step(-1);
        } else {
            leave();
            return;
        }
    }
    if (ui_icon_button(ui_id("br.forward", 0), r_left(&bar, 34), ICON_FORWARD, T(NEXT), 0) || ui_key(VK_RIGHT, 4)) step(1);
    if (ui_icon_button(ui_id("br.up", 0), r_left(&bar, 34), ICON_UP, T(BROWSE_UP), 0) || ui_key(VK_UP, 4) || (!ui_keys_taken() && ui_key(VK_BACK, 0))) up();
    r_left(&bar, 8);
    R find = r_right(&bar, K_CLAMP(bar.w * 0.34f, 130, 260));
    r_right(&bar, 8);
    path_bar(bar);
    if (dir) {
        if (ui_text_field(ui_id("br.find", 0), find, query, sizeof(query), T(BROWSE_SEARCH), ICON_SEARCH)) typed = ui.time;
        if (ui_key('F', 1)) ui_focus(ui_id("br.find", 0));
        if (typed && ui.time - typed > 0.25) load(), scroll.y = scroll.target = 0;
        if (typed) ui.animating = 1;
    }
    if (ui_key(VK_ESCAPE, 0)) {
        if (query[0]) {
            query[0] = 0;
            ui_focus(0);
            load();
        } else {
            leave();
            return;
        }
    }
    r_top(&r, 10);
    R low = r_inset(r_bottom(&r, 52), 0, 8);
    R right = r_right(&r, r.w > 620 && mode != BROWSE_FONT ? K_CLAMP(r.w * 0.32f, 230, 320) : 0); /* it tells about documents, not fonts */
    r_right(&r, right.w ? 14 : 0);
    entries(r);

    int sel = picked();
    const Entry *e = sel >= 0 ? &shown->v[sel] : NULL, *file = e && e->kind == ENTRY_FILE ? e : NULL;
    const wchar_t *folder = e && !file ? e->path : dir;
    if (right.w) {
        ui_fill(right, theme.surface, 14);
        R in = r_inset(right, 16, 14);
        if (file || folder) peek_draw(in, folder, file);
        else ui_text_wrap(in, T(BROWSE_HINT), FONT_BODY, theme.muted, 0);
    }
    buttons(low, folder, file);
}
