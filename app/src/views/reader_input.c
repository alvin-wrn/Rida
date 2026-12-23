/* Mouse and keyboard over the page: moving, selecting and following links. */
#include "addons/extensions.h"
#include "addons/formats.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "platform/speech.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"
#include "views/views.h"

#include <stdio.h>

static float press_x, press_y;
static int late;    /* pressed before the text of the page was there */
static int put_off; /* that press only closed something */

/* ---- jumps can be undone ---- */

typedef struct Place { int page; float part; } Place;
static Place back[64], fore[64];
static int nback, nfore;
static u32 back_serial;

int reader_can_return(void) { return nback > 0 && back_serial == rd.serial; }
int reader_can_forward(void) { return nfore > 0 && back_serial == rd.serial; }

static void put(Place *v, int *n) {
    if (*n == K_COUNT(back)) memmove(v, v + 1, sizeof(back) - sizeof(back[0])), --*n;
    reader_anchor_save();
    Place p = {rd.anchor_page, rd.anchor_offset};
    v[(*n)++] = p;
}

static void leave_mark(void) {
    if (!rd.nrows) return;
    if (back_serial != rd.serial) nback = 0, back_serial = rd.serial;
    nfore = 0;
    put(back, &nback);
}

void reader_jump(int page, float y) {
    leave_mark();
    reader_go(page, y);
}

void reader_return(void) {
    if (!reader_can_return()) return;
    Place p = back[--nback];
    put(fore, &nfore);
    reader_go_part(p.page, p.part);
}

void reader_forward(void) {
    if (!reader_can_forward()) return;
    Place p = fore[--nfore];
    put(back, &nback);
    reader_go_part(p.page, p.part);
}

/* ---- mouse ---- */

/* "D:/a%20b.md" as a path of Windows. */
static char *web_path(const char *s) {
    KBuf b = {0};
    for (; *s && *s != '#' && *s != '?'; s++) {
        char hex[3] = {s[0] == '%' ? s[1] : 0, s[0] == '%' && s[1] ? s[2] : 0, 0};
        unsigned v = 0;
        if (strspn(hex, "0123456789abcdefABCDEF") == 2 && sscanf(hex, "%2x", &v) == 1 && v >= ' ') k_buf_byte(&b, (u8)v), s += 2;
        else k_buf_byte(&b, (u8)(*s == '/' ? '\\' : *s));
    }
    return k_buf_cstr(&b);
}

/* A link to another file is followed only if it is a document we can read:
 * nothing is ever run. */
static int open_beside(const char *uri) {
    if (k_strnicmp(uri, "file:///", 8) || !uri[8] || uri[9] != ':' || uri[10] != '/') return 0;
    char *path = web_path(uri + 8), *dot = strrchr(path, '.');
    wchar_t *w = dot && !strchr(dot, '\\') && format_knows(dot + 1) ? k_utf8_to_wide(path) : NULL;
    if (w) app_open_document(w);
    k_free(w);
    k_free(path);
    return 1;
}

static void follow(const PageLink *l) {
    if (l->uri && *l->uri) {
        RidaEvent e;
        memset(&e, 0, sizeof(e));
        e.struct_size = sizeof(e);
        e.type = RIDA_EVENT_LINK_ACTIVATED;
        e.text = l->uri;
        e.path = rd.path;
        if (!extensions_emit(&e) && !open_beside(l->uri)) open_external(l->uri);
    } else if (l->page >= 0) {
        reader_jump(l->page, l->y);
    }
}

static const Leaf *leaf_at(float x, float y) {
    const Row *r = &rd.rows[reader_row_at(rd.scroll + (double)(y - rd.view.y))];
    const Leaf *l = &rd.leaves[r->first];
    if (r->n > 1 && x >= reader_leaf_rect(l + 1).x) l++;
    return l;
}

void reader_mouse(R r) {
    u32 id = ui_id("reader.page", 0);
    int inside = !ui.blocked && r_has(r, ui.mx, ui.my);
    for (int i = 0; i < READER_HOLES && inside; i++) inside = !r_has(reader_overlay_hole(i), ui.mx, ui.my);
    if (rd.sel_bar.w > 0 && r_has(rd.sel_bar, ui.mx, ui.my)) inside = 0;
    if (reader_talk_mouse(leaf_at(ui.mx, ui.my), inside)) return;
    if (!inside && ui.active != id) return;
    if (inside && ui.active && ui.active != id) return;
    ui.hot = id;

    const Leaf *l = leaf_at(ui.mx, ui.my);
    int layer = reader_layers_mouse(l, id, inside);
    if (layer == 1) return;
    R pr = reader_page_rect(l), lr = reader_leaf_rect(l);
    float x = (ui.mx - pr.x) / rd.zoom, y = K_CLAMP((ui.my - pr.y) / rd.zoom, l->y0, l->y1);
    const PageText *t = reader_ready(l->page) ? pagetext_get(rd.doc, l->page) : NULL;
    const PageLink *link = NULL;
    int exact = 0;
    TextPos pos = {l->page, 0, 0};
    if (t) {
        pos = pagetext_hit(t, x, y, &exact);
        for (int i = 0; i < t->nlinks && r_has(lr, ui.mx, ui.my); i++)
            if (r_has(t->links[i].r, x, y)) link = &t->links[i];
    }
    int over = exact ? reader_highlight_at(pos) : -1;
    /* the edges turn the page, as in a paper book */
    float edge = K_MIN(rd.view.w * 0.12f, 90);
    int turn = !rd.paged || exact || link || rd.selecting ? 0 : ui.mx < rd.view.x + edge ? -1 : ui.mx > rd.view.x + rd.view.w - edge ? 1 : 0;
    if (layer != 2) ui.cursor = link || turn || over >= 0 ? UI_CURSOR_HAND : exact || rd.selecting ? UI_CURSOR_TEXT : UI_CURSOR_ARROW;
    if (link && link->uri && *link->uri && !ui.down) ui_tooltip(r_make(ui.mx - 10, ui.my - 10, 20, 20), link->uri);
    if (over >= 0 && !link && !ui.down && rd.book->highlights[over].note)
        ui_tooltip(r_make(ui.mx - 10, ui.my - 10, 20, 20), rd.book->highlights[over].note);

    if (ui.right_pressed && inside) {
        reader_menu(over, link ? link->uri : NULL);
        return;
    }
    if (ui.pressed && inside) {
        ui.active = id;
        ui_focus(id);
        press_x = ui.mx;
        press_y = ui.my;
        put_off = rd.editing >= 0 || rd.has_selection;
        late = !t;
        rd.toggle_at = 0;
        rd.editing = -1;
        if (ui.shift && rd.has_selection) {
            rd.sel_b = pos;
            rd.selecting = 1;
        } else {
            reader_select_none();
            if (t && t->n && ui.clicks >= 2 && exact) {
                if (ui.clicks == 2) pagetext_word(t, pos, &rd.sel_a, &rd.sel_b);
                else pagetext_line(t, pos, &rd.sel_a, &rd.sel_b);
                rd.has_selection = 1;
                char *s = reader_selection();
                int blank = !s[strspn(s, " \r\n\t")];
                k_free(s);
                if (blank) reader_select_none();
                else reader_selected();
            } else if (t && t->n) {
                rd.sel_a = rd.sel_b = pos;
                rd.selecting = 1;
            }
        }
    }
    float moved = K_MAX(ui.mx - press_x, press_x - ui.mx) + K_MAX(ui.my - press_y, press_y - ui.my);
    if (late && t && t->n && ui.active == id) {
        rd.sel_a = pagetext_hit(t, (press_x - pr.x) / rd.zoom, (press_y - pr.y) / rd.zoom, NULL);
        rd.selecting = 1;
        late = 0;
    }
    /* also on release: the pointer may have moved since the last frame */
    if (ui.active == id && (ui.down || ui.released) && rd.selecting && t && t->n && moved > 3) {
        rd.sel_b = pos;
        rd.has_selection = textpos_compare(rd.sel_a, rd.sel_b) != 0;
        float past = ui.my < r.y + 20 ? ui.my - r.y - 20 : ui.my > r.y + r.h - 20 ? ui.my - r.y - r.h + 20 : 0;
        if (past != 0 && !rd.paged) { /* keep scrolling while the pointer is past the edge */
            rd.target += (double)(past * 12 * ui.dt);
            rd.scroll = rd.target;
            ui.animating = 1;
        } else if (past != 0) {
            static double turned;
            if (ui.time - turned > 0.7) turned = ui.time, reader_turn(past > 0 ? 1 : -1);
            ui.animating = 1;
        }
    }
    if (ui.released && ui.active == id) {
        int was = rd.selecting;
        rd.selecting = 0;
        if (was && rd.has_selection) reader_selected();
        else if (moved > 3 || ui.clicks > 1) return;
        else if (reader_layers_click(l)) return;
        else if (link) follow(link);
        else if (over >= 0) rd.editing = over;
        else if (reader_talk_click(pos, exact, l->page, x, y)) return;
        else if (turn) reader_turn(turn);
        else if (!put_off) rd.toggle_at = ui.time + 0.28;
    }
}

/* A click on the page, or beside it, hides everything that is not the page. */
void reader_toggle_bars(void) {
    if (!rd.toggle_at) return;
    ui.animating = 1;
    if (ui.time < rd.toggle_at) return;
    rd.toggle_at = 0;
    rd.quiet = rd.bars > 0.5f;
    rd.shown_at = ui.time;
}

void reader_full_screen(void) {
    window_toggle_fullscreen();
    rd.quiet = window_is_fullscreen();
}

/* ---- keyboard ---- */

void reader_find_open(void) {
    rd.find_open = 1;
    ui_focus(ui_id("find.text", 0));
}

static void scroll_by(double d) {
    rd.goal_page = -1;
    rd.target += d;
}

/* A screen forward or back, whatever the arrangement of the pages. */
static void screen(int dir) {
    if (!rd.paged) {
        scroll_by((double)(K_MAX(rd.view.h - 60, 60) * (float)dir));
        return;
    }
    const Row *r = &rd.rows[reader_row_at(rd.scroll)];
    double to = rd.target + (double)(rd.view.h * 0.9f * (float)dir), end = r->y + (double)(r->h - rd.view.h);
    if (r->h > rd.view.h + 1 && (dir > 0 ? rd.target < end - 2 : rd.target > r->y + 2)) scroll_by(to - rd.target);
    else reader_turn(dir);
}

void reader_keys(void) {
    int hit = rd.find_hit;
    if (ui_key('C', 1)) reader_copy();
    if (ui_key('F', 1)) reader_find_open();
    int f3 = ui_key(VK_F3, 0) - ui_key(VK_F3, 2);
    if (f3 && !rd.find_open) reader_find_open();
    else if (f3) reader_find_show(hit + f3);
    if (ui_key('D', 1)) reader_bookmark_toggle();
    if (ui_key('E', 1)) reader_ask();
    if (ui_key('G', 1)) ui_focus(ui_id("bar.page", 0));
    if (ui_key('T', 1)) rd.style_open = rd.quiet || !rd.style_open, rd.quiet = 0;
    if (ui_key('B', 1)) rd.sidebar = rd.quiet || !rd.sidebar, rd.quiet = 0;
    if (ui_key(VK_LEFT, 4) || (reader_can_return() && ui_key(VK_BROWSER_BACK, 0))) reader_return();
    if (ui_key(VK_RIGHT, 4) || ui_key(VK_BROWSER_FORWARD, 0)) reader_forward();
    if (ui_key(VK_ESCAPE, 0)) {
        if (rd.editing >= 0) rd.editing = -1;
        else if (rd.find_open) rd.find_open = 0, search_stop();
        else if (rd.has_selection) reader_select_none();
        else if (speech_talking()) reader_read_aloud(0);
        else if (window_is_fullscreen()) reader_full_screen();
        else if (rd.quiet) rd.quiet = 0, rd.shown_at = ui.time;
        else rd.style_open = 0;
    }
    if (ui_key(VK_F11, 0)) reader_full_screen();
    if (ui_key(VK_OEM_PLUS, 1) || ui_key(VK_ADD, 1)) reader_zoom(1.15f, rd.view.y + rd.view.h / 2);
    if (ui_key(VK_OEM_MINUS, 1) || ui_key(VK_SUBTRACT, 1)) reader_zoom(1 / 1.15f, rd.view.y + rd.view.h / 2);
    if (ui_key('0', 1)) {
        if (rd.reflow) rd.font_scale = 1.1f, reader_zoom(0.9f, 0);
        rd.fit = FIT_WIDTH;
        reader_fit();
    }
    if (ui_keys_taken() && ui.focus != ui_id("reader.page", 0)) return; /* the rest belong to a focused control */
    if (ui_key('A', 1)) reader_select_all();
    if (ui_key(VK_APPS, 0) || ui_key(VK_F10, 2)) reader_menu(-1, NULL);
    if (ui_key(VK_DOWN, 0)) rd.paged ? screen(1) : scroll_by(60);
    if (ui_key(VK_UP, 0)) rd.paged ? screen(-1) : scroll_by(-60);
    if (ui_key(VK_NEXT, 0) || ui_key(VK_SPACE, 0)) screen(1);
    if (ui_key(VK_PRIOR, 0) || ui_key(VK_SPACE, 2)) screen(-1);
    int now, total;
    reader_place(&now, &total);
    if (ui_key(VK_RIGHT, 0)) rd.paged ? reader_turn(1) : reader_go_place(now + 1);
    if (ui_key(VK_LEFT, 0)) rd.paged ? reader_turn(-1) : reader_go_place(now - 1);
    if (ui_key(VK_HOME, 0) || ui_key(VK_HOME, 1)) leave_mark(), reader_go(0, 0);
    if (ui_key(VK_END, 0) || ui_key(VK_END, 1)) {
        leave_mark();
        if (rd.paged) reader_turn(rd.nrows);
        else reader_go_part(rd.n - 1, 1);
    }
}
