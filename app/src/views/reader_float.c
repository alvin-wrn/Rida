/*
 * Small panels of extensions over the document.
 *
 * They are run before the page, so that they get the mouse and the keys first,
 * and shown after it, on top. While the mouse is on one, the page does not see it.
 */
#include "addons/extensions.h"
#include "views/reader_state.h"

#include <math.h>

#define PAD 14.0f
#define EDGE 12.0f
#define GAP 10.0f /* what ext_ui leaves below the last control */

static int pressed_here;       /* the press going on began in a panel */
static float real_x, real_y;   /* the mouse, while hidden from the page */
static int hidden;
static struct { double scroll; float x, zoom; u32 layout; } seen; /* what panels were placed for */
static UiScroll scrolls[8];

static int shown(ExtView *out, int max) {
    ExtView all[32];
    int n = 0;
    for (int i = 0, m = extension_views(RIDA_VIEW_FLOATING, all, 32); i < m && n < max; i++)
        if (extension_float(all[i])->shown) out[n++] = all[i];
    for (int i = 1; i < n; i++) /* the last one shown, on top */
        for (int k = i; k > 0 && extension_float(out[k])->order < extension_float(out[k - 1])->order; k--) {
            ExtView t = out[k];
            out[k] = out[k - 1], out[k - 1] = t;
        }
    return n;
}

int reader_float_open(int stays) {
    ExtView v[8];
    for (int i = shown(v, 8) - 1; i >= 0; i--)
        if ((extension_float(v[i])->how.stays != 0) == stays) return 1;
    return 0;
}

/* The top one if they stay; all of the others. */
void reader_float_close(int stays) {
    ExtView v[8];
    for (int i = shown(v, 8) - 1; i >= 0; i--) {
        ExtFloat *f = extension_float(v[i]);
        if (!f || !f->shown || (f->how.stays != 0) != stays) continue;
        f->shown = 0;
        ui_focus(0);
        extension_float_closed(v[i]);
        ui_redraw();
        if (stays) return;
    }
}

int reader_float_beside_selection(void) {
    ExtView v[8];
    for (int i = shown(v, 8) - 1; i >= 0; i--)
        if (extension_float(v[i])->selection) return 1;
    return 0;
}

/* The selection becomes a point of the page: it may be gone in a moment. */
static void settle(ExtFloat *f) {
    TextPos a = rd.sel_a, b = rd.sel_b;
    f->placed = 1;
    f->selection = 0;
    f->line = 0;
    f->dx = f->dy = 0;
    if (f->how.where != RIDA_FLOAT_SELECTION) return;
    f->how.where = RIDA_FLOAT_TOP;
    if (!rd.has_selection) return;
    if (textpos_compare(a, b) > 0) b = a;
    const PageText *t = b.page < rd.n ? pagetext_get(rd.doc, b.page) : NULL;
    if (!t || !t->n) return;
    const TextRun *run = &t->runs[K_MIN(b.run, t->n - 1)];
    R q = pagetext_rect(run, 0, b.run < t->n ? b.ch : run->chars);
    f->how.where = RIDA_FLOAT_POINT;
    f->how.page = b.page;
    f->how.x = q.x + q.w;
    f->how.y = q.y + q.h;
    f->line = q.h;
    f->selection = 1;
}

static R where(const ExtFloat *f, R r, float w, float h) {
    R p = r_make(r.x + (r.w - w) / 2, r.y + EDGE, w, h);
    if (f->how.where == RIDA_FLOAT_LEFT) p.x = r.x + EDGE, p.y = r.y + (r.h - h) / 2;
    if (f->how.where == RIDA_FLOAT_RIGHT) p.x = r.x + r.w - w - EDGE - 12, p.y = r.y + (r.h - h) / 2;
    if (f->how.where == RIDA_FLOAT_POINT) {
        const Leaf *best = NULL;
        for (int i = 0; i < rd.nleaves; i++) {
            const Leaf *l = &rd.leaves[i];
            if (l->page == f->how.page && (!best || f->how.y >= l->y0)) best = l;
            if (l->page > f->how.page) break;
        }
        if (best) {
            R g = reader_page_rect(best);
            float x = g.x + f->how.x * rd.zoom, y = g.y + f->how.y * rd.zoom;
            p.x = x - w / 2;
            p.y = y + 10;
            if (p.y + h > r.y + r.h - EDGE) p.y = y - f->line * rd.zoom - 10 - h; /* above it */
        }
    }
    p.x += f->dx, p.y += f->dy;
    p.x = K_CLAMP(p.x, r.x + EDGE, K_MAX(r.x + r.w - w - EDGE, r.x + EDGE));
    p.y = K_CLAMP(p.y, r.y + EDGE, K_MAX(r.y + r.h - h - EDGE, r.y + EDGE));
    return p;
}

/* How tall it is, before it is seen for the first time. */
static void measure(ExtView v, ExtFloat *f, float w) {
    int keys = ui.nkeys, chars = ui.nchars;
    u32 focus = ui.focus;
    ui.nkeys = ui.nchars = 0;
    ui.blocked++;
    ui_lift_begin();
    f->h = extension_float_draw(v, r_make(0, 0, w - 2 * PAD, 400), 0);
    ui_lift_end(0);
    ui.blocked--;
    ui.nkeys = keys, ui.nchars = chars;
    if (!ui.focus) ui.focus = focus;
}

static float width(const ExtFloat *f, R r) { return K_MIN(f->how.width > 0 ? f->how.width : 320, r.w - 2 * EDGE); }

static void panel(ExtView v, ExtFloat *f, R p, UiScroll *s, int mouse) {
    float mx = ui.mx, my = ui.my;
    u32 id = ui_id(v.key, 3), hot = ui.hot;
    if (!mouse) ui.mx = ui.my = -1;
    ui_lift_begin();
    ui_shadow(p, 13, 22, 0.45f);
    ui_fill(p, theme.raised, 13);
    R in = r_inset(p, PAD, PAD);
    if (mouse) ui.hot = id;
    int scrolling = f->h - GAP > in.h + 1;
    if (scrolling) ui_scroll_begin(ui_id(v.key, 4), r_inset(p, 0, 6), s);
    else s->y = s->target = 0, ui_clip_push(p);
    f->h = extension_float_draw(v, in, s->y);
    if (scrolling) ui_scroll_end(ui_id(v.key, 4), r_inset(p, 0, 6), s, f->h + PAD);
    else ui_clip_pop();
    ui_lift_end(1);
    if (mouse && ui.hot == id && ui.pressed) ui.active = id, ui_focus(0); /* an empty part: it can be moved */
    if (mouse && ui.hot == id) ui.cursor = UI_CURSOR_ARROW;
    if (ui.active == id && ui.down) {
        static float lx, ly;
        if (!ui.pressed) f->dx += mx - lx, f->dy += my - ly;
        lx = mx, ly = my;
    }
    if (!mouse) ui.hot = hot;
    ui.mx = mx, ui.my = my;
}

void reader_float_begin(R r) {
    ExtView v[8];
    R at[8];
    int n = shown(v, 8), over = -1;
    hidden = 0;
    seen.scroll = rd.scroll, seen.x = rd.scroll_x, seen.zoom = rd.zoom, seen.layout = reader_layout_no();
    if (!n || !rd.nrows) {
        if (!ui.down) pressed_here = 0;
        return;
    }
    for (int i = 0; i < n; i++) {
        ExtFloat *f = extension_float(v[i]);
        if (!f->placed) {
            settle(f);
            measure(v[i], f, width(f, r));
            f = extension_float(v[i]);
            if (!f || !f->shown) {
                ui_redraw();
                return;
            }
        }
        at[i] = where(f, r, width(f, r), K_MIN(f->h + 2 * PAD - GAP, r.h - 2 * EDGE));
        if (r_has(at[i], ui.mx, ui.my)) over = i;
    }
    if (ui.pressed) {
        pressed_here = over >= 0;
        if (over < 0 && r_has(r, ui.mx, ui.my) && reader_float_open(0)) { /* only to close them */
            reader_float_close(0);
            ui.pressed = 0;
            n = shown(v, 8);
            for (int i = 0; i < n; i++) at[i] = where(extension_float(v[i]), r, width(extension_float(v[i]), r), K_MIN(extension_float(v[i])->h + 2 * PAD - GAP, r.h - 2 * EDGE));
        }
    }
    int going_on = ui.down || ui.released, mine = going_on ? pressed_here : over >= 0;
    for (int i = 0; i < n; i++) {
        ExtFloat *f = extension_float(v[i]);
        if (f && f->shown) panel(v[i], f, at[i], &scrolls[i], mine && (going_on || i == over));
    }
    if (mine) {
        hidden = 1;
        real_x = ui.mx, real_y = ui.my;
        ui.mx = ui.my = -1;
        ui.pressed = 0;
        ui.wheel = ui.wheel_x = 0;
    }
    if (!going_on) pressed_here = 0;
}

void reader_float_end(void) {
    if (hidden) ui.mx = real_x, ui.my = real_y;
    hidden = 0;
    ui_lift_show();
    if (reader_float_open(0) || reader_float_open(1))
        if (seen.scroll != rd.scroll || seen.x != rd.scroll_x || seen.zoom != rd.zoom || seen.layout != reader_layout_no()) ui.animating = 1;
}
