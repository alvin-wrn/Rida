/* What is on the pages: showing it, drawing on it, rubbing it out, undoing. */
#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_PIECES 64

const u32 palette[COLORS] = {0xFF2B2B2B, 0xFFE0524A, 0xFFEE8D2D, 0xFFF0C53A, 0xFF58B368, 0xFF3F8FDE, 0xFF9A6BDB, 0xFFE56FA5};
static const char note_icon[] = "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5";

ToolState tools[TOOLS] = {{0, 2.5f, 1}, {3, 16, 0.4f}, {0, 2.5f, 1}, {1, 3, 1}, {1, 3, 1}, {1, 3, 1}, {0, 16, 1}, {3, 1, 1}};
Tool tool = PEN;
int drawing, partial, hidden;
Doc doc;

static Item live;            /* being drawn, in coordinates of the page */
static int busy;             /* a press is going on */
static float from_x, from_y; /* where it began; for the eraser, the last place */
static float hover_x, hover_y;
static int hover_page = -1;

typedef struct Size { int page; float w, h; } Size;
static Size sizes[8]; /* of the pages drawn last */
static int turn;

/* ---- items ---- */

Item *item_new(Doc *d) {
    Item x;
    memset(&x, 0, sizeof(x));
    K_PUSH(d->items, d->n, d->cap, x);
    return &d->items[d->n - 1];
}

Item *item_find(u32 id) {
    for (int i = doc.n - 1; i >= 0 && id; i--)
        if (doc.items[i].id == id) return &doc.items[i];
    return NULL;
}

void item_free(Item *it) {
    k_free(it->pts);
    k_free(it->title);
    k_free(it->text);
    it->pts = NULL;
    it->title = it->text = NULL;
}

/* ---- undo: a step is a set of things that come and go together ---- */

typedef struct Step { u32 *ids; int n, removed; } Step; /* removed: how many it deleted */
static Step steps[200];
static int nsteps, at_step; /* those from at_step on can be redone */

static void steps_drop(int from) {
    while (nsteps > from) k_free(steps[--nsteps].ids);
    at_step = K_MIN(at_step, nsteps);
}

static void step_add(const u32 *ids, int n, int removed) {
    steps_drop(at_step);
    if (nsteps == K_COUNT(steps)) {
        k_free(steps[0].ids);
        memmove(steps, steps + 1, sizeof(Step) * (size_t)(--nsteps));
    }
    Step s = {k_alloc((size_t)n * sizeof(u32)), n, removed};
    memcpy(s.ids, ids, (size_t)n * sizeof(u32));
    steps[nsteps++] = s;
    at_step = nsteps;
}

int undo_can(int redo) { return redo ? at_step < nsteps : at_step > 0; }

void undo_step(int redo) {
    if (!undo_can(redo) || busy) return;
    editor_close();
    const Step *s = &steps[redo ? at_step++ : --at_step];
    for (int i = 0; i < s->n; i++) {
        Item *it = item_find(s->ids[i]);
        if (!it) continue;
        it->gone = !it->gone;
        store_gone(it);
    }
    app->redraw(app->ctx);
}

int removed_count(void) { return at_step > 0 ? steps[at_step - 1].removed : 0; }

void items_remove(const u32 *ids, int n) {
    if (n < 1) return;
    editor_close();
    for (int i = 0; i < n; i++) {
        Item *it = item_find(ids[i]);
        if (!it) continue;
        it->gone = 1;
        store_gone(it);
    }
    step_add(ids, n, n);
    app->redraw(app->ctx);
}

/* ---- places ---- */

static float middle(const Item *it, int k) { return it->tool == NOTE ? it->box[k] : (it->box[k] + it->box[k + 2]) / 2; }

static void shift(Item *it, float dx, float dy) {
    for (int i = 0; i < it->n; i++) it->pts[i].x += dx, it->pts[i].y += dy;
    shape_box(it);
}

/* Ties it to the text it is on, so that it goes where that goes. While the text
 * is still being read it stays as it is, and this is tried again later. */
static void tie(Item *it, int page) {
    RidaAnchor a;
    float x = middle(it, 0), y = middle(it, 1);
    it->loose = !app->anchor_make(app->ctx, page, x, y, &a);
    if (it->loose) {
        RidaAnchor plain = {page, -1, -1, 0, 0, 0};
        it->at = plain;
        return;
    }
    it->at = a;
    shift(it, -x, -y);
    it->layout = 0;
    it->rev++;
}

static int locate_page(Item *it, u32 layout) {
    if (it->layout == layout) return it->page;
    int page = app->anchor_page(app->ctx, &it->at);
    it->found = 0;
    if (page < 0) return -1;
    it->page = page;
    it->layout = layout;
    return page;
}

static int locate(Item *it) {
    if (it->found) return 1;
    int counting = it->at.chars < -1;
    if (!app->anchor_find(app->ctx, &it->at, &it->place)) return 0;
    it->found = 1;
    it->page = it->place.page;
    if (counting && it->at.chars >= 0) store_put(it); /* now it is known for good */
    return 1;
}

static u32 last_layout;

void items_locate(void) {
    for (int i = 0; i < doc.n; i++)
        if (!doc.items[i].gone && last_layout) locate_page(&doc.items[i], last_layout);
}

/* ---- drawing ---- */

static int dark(u32 c) { return (c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255) < 1280; }

static u32 color_of(const Item *it, u32 paper, float opacity) {
    u32 c = it->color ? palette[it->color] : dark(paper) ? 0xFFEDE6DAu : 0xFF1F1F1Fu;
    return (c & 0xFFFFFF) | (u32)(K_CLAMP(opacity, 0.02f, 1) * 255 + 0.5f) << 24;
}

static void draw_note(const RidaPaint *p, const Item *it, float x, float y, float scale) {
    float w = (it->box[2] - it->box[0]) * scale, h = (it->box[3] - it->box[1]) * scale;
    u32 c = color_of(it, p->paper, 1);
    int open = editor_item() == it->id;
    x += it->box[0] * scale, y += it->box[1] * scale;
    p->rect(p->ctx, x, y, w, h, 5, (c & 0xFFFFFF) | (open ? 0x60000000u : 0x38000000u));
    if (it == &live) return;
    float side = 26 / p->zoom, ix = x + w + side * 0.3f, iy = y + side * 0.2f; /* on its corner, not over the text */
    ix = K_MIN(ix, p->width - side / 2), iy = K_MAX(iy, side / 2);
    p->rect(p->ctx, ix - side / 2, iy - side / 2, side, side, side / 2, c);
    p->icon(p->ctx, note_icon, ix, iy, 16, dark(c) ? 0xFFFFFFFFu : 0xFF1F1F1Fu);
}

static void draw_stroke(const RidaPaint *p, const Item *it, float x, float y, float scale, u64 key) {
    RidaStroke s = {sizeof(s), it->flags, it->pts, it->n, color_of(it, p->paper, it->opacity), it->width, x, y, scale, key, {0, 0, 0, 0}};
    memcpy(s.box, it->box, sizeof(s.box));
    p->stroke(p->ctx, &s);
}

void canvas_draw(void *user, const RidaPaint *p) {
    (void)user;
    last_layout = p->layout;
    int k = 0;
    while (k < K_COUNT(sizes) && !(sizes[k].page == p->page && sizes[k].w > 0)) k++;
    if (k == K_COUNT(sizes)) k = turn++ % K_COUNT(sizes);
    Size size = {p->page, p->width, p->height};
    sizes[k] = size;
    if (hidden && !drawing) return;
    for (int i = 0; i < doc.n; i++) {
        Item *it = &doc.items[i];
        if (it->gone || locate_page(it, p->layout) != p->page) continue;
        if (it->loose) {
            tie(it, p->page);
            if (!it->loose) store_put(it), locate_page(it, p->layout);
        }
        if (!locate(it) || it->page != p->page) continue;
        const RidaPlace *at = &it->place;
        float grow = it->width + 40 / p->zoom, y0 = at->y + it->box[1] * at->scale - grow, y1 = at->y + it->box[3] * at->scale + grow;
        if (y1 < p->y0 || y0 > p->y1) continue;
        if (it->tool == NOTE) draw_note(p, it, at->x, at->y, at->scale);
        else draw_stroke(p, it, at->x, at->y, at->scale, (u64)it->id << 32 | (it->rev & 0x7FFFFFFF) << 1 | 1);
    }
    if (busy && tool != ERASER && live.page == p->page && live.n) {
        if (live.tool == NOTE) draw_note(p, &live, 0, 0, 1);
        else draw_stroke(p, &live, 0, 0, 1, 0);
    }
    if (drawing && tool == ERASER && hover_page == p->page) {
        float r = tools[ERASER].width / 2;
        p->rect(p->ctx, hover_x - r, hover_y - r, 2 * r, 2 * r, r, dark(p->paper) ? 0x50FFFFFFu : 0x40000000u);
    }
}

/* ---- the eraser ---- */

static u32 *touched; /* what was there before and is not now; then what was born */
static int ntouched, ctouched;

static void rub(int page, float x, float y) {
    float r = tools[ERASER].width / 2;
    for (int i = 0, n = doc.n; i < n; i++) {
        Item *it = &doc.items[i];
        if (it->gone || it->tool == NOTE || it->layout != last_layout || it->page != page || !it->found) continue;
        float s = it->place.scale, ax = (from_x - it->place.x) / s, ay = (from_y - it->place.y) / s, bx = (x - it->place.x) / s, by = (y - it->place.y) / s;
        if (!shape_touched(it, ax, ay, bx, by, r / s)) continue;
        Piece pieces[MAX_PIECES];
        int m = partial ? shape_rub(it, ax, ay, bx, by, r / s, pieces, MAX_PIECES) : 0;
        it->gone = 1;
        if (!it->fresh) K_PUSH(touched, ntouched, ctouched, it->id);
        for (int k = 0; k < m; k++) {
            Item *q = item_new(&doc);
            it = &doc.items[i]; /* the array may have moved */
            *q = *it;
            q->id = doc.next_id++;
            q->rev = 0;
            q->gone = 0;
            q->fresh = 1;
            q->flags &= ~(u32)RIDA_STROKE_CLOSED;
            q->pts = pieces[k].pts;
            q->n = pieces[k].n;
            shape_box(q);
        }
    }
}

static void rub_end(int keep) {
    int removed = ntouched;
    for (int i = 0; i < ntouched; i++) {
        Item *it = item_find(touched[i]);
        if (it && keep) store_gone(it);
        else if (it) it->gone = 0;
    }
    for (int i = 0; i < doc.n; i++) {
        Item *it = &doc.items[i];
        if (!it->fresh) continue;
        if (keep && !it->gone) {
            if (it->flags & RIDA_STROKE_SMOOTH) shape_simplify(it, 0.08f);
            store_put(it);
            K_PUSH(touched, ntouched, ctouched, it->id);
            continue;
        }
        item_free(it);
        memmove(it, it + 1, (size_t)(--doc.n - i) * sizeof(Item));
        i--;
    }
    if (keep && ntouched) step_add(touched, ntouched, removed);
    ntouched = 0;
}

/* ---- the mouse ---- */

static void inside_page(int page, float *x, float *y) {
    for (int i = 0; i < K_COUNT(sizes); i++)
        if (sizes[i].page == page && sizes[i].w > 0) *x = K_CLAMP(*x, 0, sizes[i].w), *y = K_CLAMP(*y, 0, sizes[i].h);
}

static void begin(RidaPointer *p) {
    RidaAnchor a;
    const ToolState *s = &tools[tool];
    busy = 1;
    from_x = p->x, from_y = p->y;
    if (tool == ERASER) {
        rub(p->page, p->x, p->y);
        return;
    }
    (void)app->anchor_make(app->ctx, p->page, p->x, p->y, &a); /* so that the text is there by the end */
    item_free(&live);
    memset(&live, 0, sizeof(live));
    live.tool = tool;
    live.page = p->page;
    live.color = s->color;
    live.width = s->width;
    live.opacity = s->opacity;
    if (tool != PEN && tool != MARKER) return;
    RidaPoint q = {p->x, p->y, 1};
    int cap = 0;
    K_PUSH(live.pts, live.n, cap, q);
    live.flags = RIDA_STROKE_SMOOTH;
    shape_box(&live);
}

static void go_on(RidaPointer *p, int end) {
    float x = p->x, y = p->y;
    if (tool == ERASER) {
        rub(p->page, x, y);
        from_x = x, from_y = y;
        return;
    }
    inside_page(p->page, &x, &y);
    if (tool != PEN && tool != MARKER) {
        shape_make(&live, tool, from_x, from_y, x, y, (p->modifiers & RIDA_MOD_SHIFT) != 0);
        return;
    }
    RidaPoint last = live.pts[live.n - 1], q = {x, y, 1};
    float dx = x - last.x, dy = y - last.y, d = sqrtf(dx * dx + dy * dy);
    if (d * p->zoom < (end ? 0.5f : 1.5f)) return;
    if (!end) q.x = last.x + dx * 0.7f, q.y = last.y + dy * 0.7f; /* takes the trembling away */
    live.pts = k_realloc(live.pts, (size_t)(live.n + 64) / 64 * 64 * sizeof(RidaPoint));
    live.pts[live.n++] = q;
    shape_box(&live);
}

static void finish(RidaPointer *p) {
    int note = tool == NOTE;
    float least = 4 / p->zoom;
    if (tool == ERASER) {
        rub_end(1);
        return;
    }
    if (!live.n) return;
    if (tool != PEN && tool != MARKER && live.box[2] - live.box[0] < least && live.box[3] - live.box[1] < least) return; /* only a click */
    if (note && (live.box[2] - live.box[0] < 2 * least || live.box[3] - live.box[1] < 2 * least)) return;
    if (tool == PEN || tool == MARKER) shape_simplify(&live, 0.25f / p->zoom);
    Item *it = item_new(&doc);
    *it = live;
    memset(&live, 0, sizeof(live));
    it->id = doc.next_id++;
    it->time = app_time();
    if (note) {
        RidaPoint a = {it->box[0], it->box[1], 1}, b = {it->box[2], it->box[3], 1};
        it->pts[0] = a, it->pts[1] = b;
        it->title = k_strdup("");
        it->text = k_strdup("");
    }
    it->layout = 0;
    tie(it, p->page);
    store_put(it);
    step_add(&it->id, 1, 0);
    locate_page(it, last_layout);
    locate(it);
    if (note) editor_open(it);
}

static Item *note_at(int page, float x, float y, float zoom, int *icon) {
    float side = 26 / zoom;
    for (int i = doc.n - 1; i >= 0; i--) {
        Item *it = &doc.items[i];
        if (it->gone || it->tool != NOTE || it->page != page || !it->found || it->layout != last_layout) continue;
        const RidaPlace *at = &it->place;
        float x0 = at->x + it->box[0] * at->scale, y0 = at->y + it->box[1] * at->scale, x1 = at->x + it->box[2] * at->scale, y1 = at->y + it->box[3] * at->scale;
        *icon = fabsf(x - (x1 + side * 0.3f)) < side * 0.6f && fabsf(y - (y0 + side * 0.2f)) < side * 0.6f;
        if (*icon || (x >= x0 && x < x1 && y >= y0 && y < y1)) return it;
    }
    return NULL;
}

int canvas_pointer(void *user, RidaPointer *p) {
    (void)user;
    int icon = 0;
    Item *note;
    switch (p->type) {
    case RIDA_POINTER_HOVER:
        if (hover_page != -1 || p->page != -1) app->redraw(app->ctx);
        hover_page = p->page, hover_x = p->x, hover_y = p->y;
        note = p->page >= 0 && !hidden && !busy && (!drawing || tool == NOTE) ? note_at(p->page, p->x, p->y, p->zoom, &icon) : NULL;
        if (note && (icon || drawing)) {
            p->cursor = RIDA_CURSOR_HAND;
            p->tip = note->title && *note->title ? note->title : note->text;
            return 1;
        }
        p->cursor = RIDA_CURSOR_CROSS;
        return drawing;
    case RIDA_POINTER_DOWN:
        if (!drawing) return 0;
        if (tool == NOTE && (note = note_at(p->page, p->x, p->y, p->zoom, &icon)) != NULL) {
            editor_open(note);
            return 0;
        }
        hidden = 0;
        begin(p);
        return 1;
    case RIDA_POINTER_MOVE:
        if (!busy) return 0;
        hover_page = p->page, hover_x = p->x, hover_y = p->y;
        go_on(p, 0);
        p->cursor = RIDA_CURSOR_CROSS;
        return 1;
    case RIDA_POINTER_UP:
        if (!busy) return 0;
        go_on(p, 1);
        finish(p);
        busy = 0;
        return 1;
    case RIDA_POINTER_CANCEL:
        if (busy && tool == ERASER) rub_end(0);
        item_free(&live);
        memset(&live, 0, sizeof(live));
        busy = 0;
        return 1;
    case RIDA_POINTER_CLICK:
        if (hidden || !(note = note_at(p->page, p->x, p->y, p->zoom, &icon))) return 0;
        editor_open(note);
        return 1;
    case RIDA_POINTER_END:
        drawing = 0;
        tools_show(0);
        return 1;
    default: return 0;
    }
}

void canvas_tool(Tool t) {
    char s[8];
    if (busy) return;
    tool = t;
    snprintf(s, sizeof(s), "%d", (int)t);
    app->setting_set(app->ctx, "tool", s);
    app->redraw(app->ctx);
}

void canvas_mode(int on) {
    if (on && !doc.path) return;
    drawing = on;
    app->capture_pointer(app->ctx, "canvas", on);
    tools_show(on);
}

void canvas_reset(void) {
    steps_drop(0);
    ntouched = 0;
    busy = 0;
    hover_page = -1;
    last_layout = 0;
    item_free(&live);
    memset(&live, 0, sizeof(live));
    memset(sizes, 0, sizeof(sizes));
}

void canvas_start(void) {
    const RidaLayer l = {sizeof(l), "canvas", canvas_draw, canvas_pointer, NULL};
    app->add_layer(app->ctx, &l);
}
