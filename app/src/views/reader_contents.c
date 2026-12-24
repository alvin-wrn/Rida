/* Table of contents: a tree whose branches open and close. */
#include "core/i18n.h"
#include "library/shelf.h"
#include "ui/icon.h"
#include "views/reader_state.h"

#include <stdio.h>
#include <stdlib.h>

#define ROW 34.0f
#define FEW 30 /* a short one is shown whole */

static const OutlineItem *seen; /* the outline that `open` and `rows` belong to */
static int nseen;
static u8 *open;
static int *rows, nrows, dirty;
static char query[96];

static int branch(int i) { return i + 1 < rd.noutline && rd.outline[i + 1].level > rd.outline[i].level; }

/* Which branches are open is kept with the book: "count:3,8,21". */
static void keep(void) {
    KBuf b = {0};
    k_buf_fmt(&b, "%d:", rd.noutline);
    for (int i = 0; i < rd.noutline; i++)
        if (open[i] && branch(i)) k_buf_fmt(&b, "%d,", i);
    char *s = k_buf_cstr(&b);
    book_set(&rd.book->sections, s);
    k_free(s);
}

static void restore(void) {
    char *p = rd.book->sections;
    int tops = 0, all = rd.noutline <= FEW;
    memset(open, all, (size_t)rd.noutline);
    if (p && strtol(p, &p, 10) == rd.noutline && *p == ':') {
        memset(open, 0, (size_t)rd.noutline);
        for (p++; *p; p += *p == ',') {
            char *end;
            long i = strtol(p, &end, 10);
            if (end == p) break;
            if (i >= 0 && i < rd.noutline) open[i] = 1;
            p = end;
        }
        return;
    }
    for (int i = 0; i < rd.noutline; i++) tops += rd.outline[i].level == rd.outline[0].level;
    if (tops == 1) open[0] = 1; /* everything hangs from the title of the book */
}

static void list_rows(void) {
    int hide = 1 << 30; /* deeper than this is inside a closed branch */
    nrows = 0;
    for (int i = 0; i < rd.noutline; i++) {
        const OutlineItem *o = &rd.outline[i];
        if (query[0]) {
            if (text_contains(o->title, query)) rows[nrows++] = i;
            continue;
        }
        if (o->level > hide) continue;
        hide = open[i] ? 1 << 30 : o->level;
        rows[nrows++] = i;
    }
    dirty = 0;
}

static void follow_outline(void) {
    if (seen == rd.outline && nseen == rd.noutline) return;
    seen = rd.outline;
    nseen = rd.noutline;
    open = k_realloc(open, (size_t)rd.noutline + 1);
    rows = k_realloc(rows, ((size_t)rd.noutline + 1) * sizeof(*rows));
    query[0] = 0;
    restore();
    dirty = 1;
}

static void open_all(int on) {
    memset(open, on, (size_t)rd.noutline);
    dirty = 1;
    rd.panel_scroll.target = 0;
    keep();
}

/* The entry being read. */
static int current(void) {
    int here = -1;
    float at = rd.nrows ? rd.leaves[rd.rows[reader_row_at(rd.scroll)].first].y0 : 0;
    if (rd.sheets && rd.nrows) {
        double middle = rd.scroll + (double)rd.view.h * 0.4;
        const Leaf *l = &rd.leaves[rd.rows[reader_row_at(middle)].first];
        at = K_CLAMP(l->y0 + (float)(middle - l->y) / rd.zoom, l->y0, l->y1) - rd.view.h * 0.4f / rd.zoom;
    } else if (!rd.paged && rd.nrows) at = (float)((rd.scroll - rd.leaves[rd.pages[rd.page].leaf].y) / (double)rd.zoom);
    for (int i = 0; i < rd.noutline; i++) {
        const OutlineItem *o = &rd.outline[i];
        if (o->page >= 0 && (o->page < rd.page || (o->page == rd.page && o->y <= at + rd.view.h * 0.4f / rd.zoom))) here = i;
    }
    return here;
}

void reader_contents_draw(R r) {
    static double drawn;
    u32 id = ui_id("panel.contents", 0);
    if (!rd.noutline) {
        ui_text_wrap(r_inset(r, 20, 16), T(NO_CONTENTS), FONT_BODY, theme.muted, 0);
        return;
    }
    follow_outline();
    R top = r_inset(r_top(&r, 48), 12, 5);
    int any = 0, closed = 0;
    for (int i = 0; i < rd.noutline; i++)
        if (branch(i)) any = 1, closed |= !open[i];
    if (any) {
        if (ui_icon_button(ui_id("panel.all", 0), r_right(&top, 36), closed ? ICON_EXPAND : ICON_COLLAPSE, closed ? T(EXPAND_ALL) : T(COLLAPSE_ALL), 0)) open_all(closed);
        r_right(&top, 6);
    }
    if (ui_text_field(ui_id("panel.find", 0), top, query, sizeof(query), T(CONTENTS_FIND), ICON_SEARCH)) dirty = 1, rd.panel_scroll.y = rd.panel_scroll.target = 0;
    if (rd.outline_guessed) ui_text_wrap(r_inset(r_top(&r, 40), 20, 0), T(CONTENTS_GUESSED), FONT_SMALL, theme.muted, 2);
    if (dirty) list_rows();

    /* the entry being read, or the closed branch it is in */
    int here = current(), mark = -1;
    for (int k = 0; k < nrows && rows[k] <= here; k++) mark = k;
    if (query[0] && mark >= 0 && rows[mark] != here) mark = -1;
    if (ui.time - drawn > 0.5 && mark >= 0) /* just opened: go to it */
        rd.panel_scroll.y = rd.panel_scroll.target = K_MAX((float)mark * ROW - r.h * 0.4f, 0), rd.panel_scroll.content = (float)nrows * ROW + 80;
    drawn = ui.time;

    ui_scroll_begin(id, r, &rd.panel_scroll);
    int first = K_MAX((int)(rd.panel_scroll.y / ROW), 0), last = K_MIN(first + (int)(r.h / ROW) + 2, nrows), turn = -1;
    for (int k = first; k < last; k++) {
        int i = rows[k], on = k == mark;
        const OutlineItem *o = &rd.outline[i];
        R row = r_make(r.x + 8, r.y + 4 + (float)k * ROW - rd.panel_scroll.y, r.w - 24, ROW - 2);
        float h, indent = query[0] ? 8 : 4 + (float)K_MIN(o->level, 8) * 14;
        R t = r_make(row.x + indent, row.y, row.w - indent - 8, row.h), arrow = r_left(&t, query[0] ? 0 : 22);
        int folds = !query[0] && branch(i), over = folds && r_has(arrow, ui.mx, ui.my) && r_has(r, ui.mx, ui.my);
        if (folds && ui_click(ui_id("panel.fold", i), arrow, &h)) turn = i;
        ui.blocked += over; /* a click on the arrow is not one on the row */
        if (ui_click(ui_id("panel.item", i), row, &h)) {
            if (o->page >= 0) reader_jump(o->page, o->y);
            else if (folds) turn = i;
        }
        ui.blocked -= over;
        ui_fill(row, on ? theme.accent_soft : ui_alpha(theme.hover, h), 8);
        if (folds) ui_icon(arrow, open[i] ? ICON_DOWN : ICON_FORWARD, 13, over ? theme.text : on ? theme.accent : theme.muted);
        if (!rd.reflow && o->page >= 0) {
            char s[16];
            snprintf(s, sizeof(s), "%d", o->page + 1);
            ui_text(r_right(&t, 34), s, FONT_SMALL, theme.muted, UI_RIGHT);
        }
        const UiFont f = o->level ? FONT_BODY : FONT_STRONG;
        ui_text(t, o->title, f, on ? theme.accent : o->level ? theme.muted : theme.text, UI_LEFT);
        if (h > 0.9f && ui_text_width(o->title, f) > t.w) ui_tooltip(row, o->title);
    }
    ui_scroll_end(id, r, &rd.panel_scroll, (float)nrows * ROW + 80);
    if (turn >= 0) {
        open[turn] = !open[turn];
        dirty = 1;
        keep();
        ui_redraw();
    }
}