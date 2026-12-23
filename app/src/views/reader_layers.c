/* Layers that extensions draw over the pages, and the mouse on them. */
#include "views/reader_layers.h"

#include "addons/extensions.h"
#include "addons/guard.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "render/ink.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"

#include <math.h>
#include <stdio.h>

#define MAX_LAYERS 16

static char captured[160], owner[160], hovered[160]; /* keys, "" = none */
static int owner_leaf, hover_seen;
static float last_x, last_y;

static int layer_find(const char *key, ExtLayer *out) {
    ExtLayer l[MAX_LAYERS];
    int n = *key ? extension_layers(l, MAX_LAYERS) : 0;
    for (int i = 0; i < n; i++)
        if (!strcmp(l[i].key, key)) return *out = l[i], 1;
    return 0;
}

/* ---- drawing ---- */

typedef struct Over { R r; char text[300]; const char *svg; u32 color; } Over; /* goes above the strokes */

typedef struct Painter { R page; Over *over; int n, cap; } Painter;
static Painter painter;

static R on_screen(const Painter *p, float x, float y, float w, float h) {
    return r_make(p->page.x + x * rd.zoom, p->page.y + y * rd.zoom, w * rd.zoom, h * rd.zoom);
}

static void paint_stroke(void *c, const RidaStroke *s) { (void)c, ink_stroke(s); }

static void paint_rect(void *c, float x, float y, float w, float h, float radius, uint32_t argb) {
    R r = on_screen(c, x, y, w, h);
    if (ui_visible(r)) ui_fill(r, argb, radius * rd.zoom);
}

static void put_over(Painter *p, R r, const char *text, const char *svg, u32 color) {
    Over o;
    if (!ui_visible(r)) return;
    o.r = r;
    o.svg = svg;
    o.color = color;
    k_strlcpy(o.text, text, sizeof(o.text));
    K_PUSH(p->over, p->n, p->cap, o);
}

static void paint_icon(void *c, const char *svg, float x, float y, float size, uint32_t argb) {
    R r = on_screen(c, x, y, 0, 0);
    if (svg) put_over(c, r_make(r.x - size / 2, r.y - size / 2, size, size), "", svg, argb);
}

static void paint_text(void *c, float x, float y, float w, float h, const char *s, uint32_t argb) {
    if (s) put_over(c, on_screen(c, x, y, w, h), s, NULL, argb);
}

void reader_layers_draw(const Leaf *l) {
    ExtLayer layers[MAX_LAYERS];
    int n = extension_layers(layers, MAX_LAYERS);
    if (n) {
        const Page *g = &rd.pages[l->page];
        R r = reader_page_rect(l), c = ui_clip();
        RidaPaint p = {sizeof(p), &painter, l->page, g->w, g->h, 0, 0, 0, 0, rd.zoom, reader_paper(), reader_layout_no(),
                       paint_stroke, paint_rect, paint_icon, paint_text};
        p.x0 = K_MAX((c.x - r.x) / rd.zoom, 0), p.x1 = K_MIN((c.x + c.w - r.x) / rd.zoom, g->w);
        p.y0 = K_MAX((c.y - r.y) / rd.zoom, 0), p.y1 = K_MIN((c.y + c.h - r.y) / rd.zoom, g->h);
        painter.page = r;
        for (int i = 0; i < n; i++) {
            char id[200];
            snprintf(id, sizeof(id), "%s %d %u", layers[i].key, l->page, rd.serial);
            painter.n = 0;
            ink_begin(k_hash(id, strlen(id), 0));
            GuardCall g2 = guard_enter(layers[i].owner);
            layers[i].draw(layers[i].user, &p);
            guard_leave(g2);
            ink_end(r, rd.zoom);
            for (int k = 0; k < painter.n; k++) {
                const Over *o = &painter.over[k];
                if (o->svg) ui_icon(o->r, o->svg, o->r.w, o->color);
                else ui_text(o->r, o->text, FONT_SMALL, o->color, UI_LEFT);
            }
        }
    }
    reader_flash_draw(l);
}

/* ---- mouse ---- */

static int send(const char *key, int type, int page, float x, float y) {
    ExtLayer l;
    if (!layer_find(key, &l) || !l.pointer) return 0;
    RidaPointer p = {sizeof(p), type, page, x, y, rd.zoom, ui.ctrl | ui.shift << 1 | ui.alt << 2, ui.clicks, RIDA_CURSOR_DEFAULT, NULL};
    static const int cursors[] = {-1, UI_CURSOR_ARROW, UI_CURSOR_HAND, UI_CURSOR_TEXT, UI_CURSOR_CROSS};
    GuardCall g = guard_enter(l.owner);
    int took = l.pointer(l.user, &p);
    guard_leave(g);
    if (took && p.cursor > 0 && p.cursor < K_COUNT(cursors)) ui.cursor = cursors[p.cursor];
    if (took && p.tip && *p.tip && !ui.down && ui.mx >= 0) ui_tooltip(r_make(ui.mx - 10, ui.my - 10, 20, 20), p.tip);
    return took;
}

static void drop_press(void) {
    char key[160];
    memcpy(key, owner, sizeof(key));
    owner[0] = 0;
    if (key[0]) send(key, RIDA_POINTER_CANCEL, -1, 0, 0);
}

void reader_layer_capture(const char *key, int on) {
    char was[160];
    memcpy(was, captured, sizeof(was));
    if (on ? !strcmp(was, key) : strcmp(was, key) != 0) return;
    k_strlcpy(captured, on ? key : "", sizeof(captured));
    if (was[0] && !strcmp(owner, was)) drop_press();
    if (was[0]) send(was, RIDA_POINTER_END, -1, 0, 0);
    if (on) reader_select_none();
    ui_redraw();
}

void reader_layer_removed(const char *key) {
    if (!strcmp(owner, key)) owner[0] = 0;
    if (!strcmp(hovered, key)) hovered[0] = 0;
    if (!strcmp(captured, key)) captured[0] = 0;
}

static void place(const Leaf *l, float *x, float *y) {
    R r = reader_page_rect(l);
    *x = (ui.mx - r.x) / rd.zoom;
    *y = (ui.my - r.y) / rd.zoom;
}

static void hover(const char *key) {
    if (hovered[0] && strcmp(hovered, key)) {
        char was[160];
        memcpy(was, hovered, sizeof(was));
        hovered[0] = 0;
        send(was, RIDA_POINTER_HOVER, -1, 0, 0);
    }
    k_strlcpy(hovered, key, sizeof(hovered));
}

int reader_layers_mouse(const Leaf *l, u32 id, int inside) {
    ExtLayer layers[MAX_LAYERS];
    float x, y;
    hover_seen = 1;
    if (owner[0]) {
        /* the page where it began, unless this is another part of it */
        const Leaf *from = l->page == rd.leaves[K_MIN(owner_leaf, rd.nleaves - 1)].page ? l : &rd.leaves[K_MIN(owner_leaf, rd.nleaves - 1)];
        place(from, &x, &y);
        if (ui.released) {
            char key[160];
            memcpy(key, owner, sizeof(key));
            owner[0] = 0;
            send(key, RIDA_POINTER_UP, from->page, x, y);
        } else if (x != last_x || y != last_y) {
            send(owner, RIDA_POINTER_MOVE, from->page, x, y);
        } else {
            send(owner, RIDA_POINTER_HOVER, from->page, x, y); /* only for the cursor */
        }
        last_x = x, last_y = y;
        return 1;
    }
    place(l, &x, &y);
    int n = inside && !ui.active ? extension_layers(layers, MAX_LAYERS) : 0, over = r_has(reader_leaf_rect(l), ui.mx, ui.my);
    if (captured[0]) {
        ui.cursor = over ? UI_CURSOR_CROSS : UI_CURSOR_ARROW;
        if (!over) hover("");
        else if (inside && !ui.pressed) hover(captured), send(captured, RIDA_POINTER_HOVER, l->page, x, y);
        if (!ui.pressed || !inside) return 1;
        ui.active = id;
        ui_focus(id);
        if (over && send(captured, RIDA_POINTER_DOWN, l->page, x, y)) {
            memcpy(owner, captured, sizeof(owner));
            owner_leaf = (int)(l - rd.leaves);
            last_x = x, last_y = y;
        }
        return 1;
    }
    for (int i = n - 1; i >= 0 && over; i--) {
        if (!layers[i].pointer) continue;
        if (ui.pressed && send(layers[i].key, RIDA_POINTER_DOWN, l->page, x, y)) {
            ui.active = id;
            ui_focus(id);
            k_strlcpy(owner, layers[i].key, sizeof(owner));
            owner_leaf = (int)(l - rd.leaves);
            last_x = x, last_y = y;
            return 1;
        }
        int before = ui.cursor;
        if (!ui.pressed && send(layers[i].key, RIDA_POINTER_HOVER, l->page, x, y)) {
            hover(layers[i].key);
            if (ui.cursor == before) ui.cursor = UI_CURSOR_HAND;
            return 2; /* something is there, but the press may still be for the text */
        }
    }
    if (!ui.pressed && !ui.down) hover("");
    return 0;
}

int reader_layers_click(const Leaf *l) {
    ExtLayer layers[MAX_LAYERS];
    float x, y;
    int n = extension_layers(layers, MAX_LAYERS);
    place(l, &x, &y);
    if (!r_has(reader_leaf_rect(l), ui.mx, ui.my)) return 0;
    for (int i = n - 1; i >= 0; i--)
        if (send(layers[i].key, RIDA_POINTER_CLICK, l->page, x, y)) return 1;
    return 0;
}

/* ---- about the document ---- */

static struct { u32 serial; char author[300], series[300]; } about;

typedef struct Ask { Document *d; u32 serial; char author[300], series[300]; } Ask;

static void ask_work(void *arg) {
    Ask *a = arg;
    AcquireSRWLockShared(&a->d->lock);
    a->d->f->metadata(a->d->d, "author", a->author, sizeof(a->author));
    a->d->f->metadata(a->d->d, "series", a->series, sizeof(a->series));
    ReleaseSRWLockShared(&a->d->lock);
}

static void ask_done(void *arg) {
    Ask *a = arg;
    if (a->serial == rd.serial) {
        memcpy(about.author, a->author, sizeof(about.author));
        memcpy(about.series, a->series, sizeof(about.series));
    }
    document_unref(a->d);
    k_free(a);
}

static void ask(void) {
    if (about.serial == rd.serial) return;
    memset(&about, 0, sizeof(about));
    about.serial = rd.serial;
    if (!rd.doc->f->metadata) return;
    Ask *a = k_alloc(sizeof(*a));
    document_ref(rd.doc);
    a->d = rd.doc;
    a->serial = rd.serial;
    job_run(JOB_SOON, ask_work, ask_done, a);
}

void reader_info(const char *key, char *out, size_t size) {
    const char *s = NULL;
    *out = 0;
    if (!rd.doc || !rd.book) return;
    if (!strcmp(key, "title")) s = rd.title;
    else if (!strcmp(key, "author")) s = book_author(rd.book), s = s && *s ? s : about.author;
    else if (!strcmp(key, "series")) s = book_series(rd.book), s = s && *s ? s : about.series;
    if (s) k_strlcpy(out, s, size);
    if (strcmp(key, "format")) return;
    const wchar_t *dot = wcsrchr(path_file_name(rd.doc->path), L'.');
    char *u = dot ? k_wide_to_utf8(dot + 1) : k_strdup("");
    for (char *p = u; *p; p++)
        if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    k_strlcpy(out, u, size);
    k_free(u);
}

/* ---- each frame ---- */

static u32 layout_no = 1;
static LONG layout_epoch;
u32 reader_layout_no(void) { return layout_no; }
int reader_layout_epoch(void) { return (int)(layout_epoch & 0xFFFFFF); }

static void watch_layout(void) {
    static u32 serial;
    static int flow;
    int n;
    /* what is on the screen is still the old one: its text goes with it */
    if (serial == rd.serial && (rd.relayout || rd.relayout_at)) return;
    int known = reader_flow_starts(&n) != NULL;
    if (serial == rd.serial && layout_epoch == rd.doc->epoch && flow == known) return;
    int same_document = serial == rd.serial;
    serial = rd.serial, layout_epoch = rd.doc->epoch, flow = known;
    layout_no++;
    if (same_document) extensions_emit_text(RIDA_EVENT_LAYOUT_CHANGED, NULL);
}

void reader_layers_begin(R r) {
    ask();
    watch_layout();
    hover_seen = 0;
    reader_talk_begin(r);
    if (ui.blocked == 0) {
        if (reader_float_open(0) && ui_key(VK_ESCAPE, 0)) reader_float_close(0);
        else if (captured[0] && ui_key(VK_ESCAPE, 0)) reader_layer_capture(captured, 0);
        else if (!ui_typing() && reader_float_open(1) && !rd.has_selection && !rd.find_open && ui_key(VK_ESCAPE, 0)) reader_float_close(1);
    }
    reader_float_begin(r);
    reader_visit_step();
}

void reader_layers_end(void) {
    reader_float_end();
    reader_talk_end();
    if (!hover_seen) hover("");
    if (owner[0] && !ui.down && !ui.released) drop_press(); /* the window lost the mouse */
    ink_frame_end();
}

void reader_layers_leave(void) {
    if (captured[0]) reader_layer_capture(captured, 0);
    drop_press();
    hovered[0] = 0;
    reader_float_close(0);
}
