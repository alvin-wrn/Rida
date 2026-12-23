#include "addons/ext_ui.h"

#include "ui/icon.h"

#include <math.h>
#include <stdio.h>

#define GAP 10.0f
#define ROW 36.0f
#define TIGHT 6.0f   /* between the controls of a row */
#define COLUMN 24.0f /* between columns */
#define MAX_ROW 16
#define MAX_COLUMNS 6

typedef struct Flow {
    u32 seed, ground;
    float x, y, w;
    int in_group, back; /* its background, still without a height */
    float group_y;
    u32 mark;
    /* a row of controls; without widths, each is as wide as it wants */
    int in_row, widths, item;
    float cells[MAX_ROW], row_x, row_y, row_h;
    int columns, column;
    float column_w[MAX_COLUMNS], column_x, columns_x, columns_y, columns_w, columns_end;
    UiScroll *scroll;
    u32 scroll_id;
    R scroll_r;
    float scroll_top, scroll_w, bottom; /* bottom: of what can be seen */
} Flow;

/* ---- places ---- */

/* The share of each one; those with 0 or less divide what is left. */
static void share(const float *in, float *out, int n, float w, float gap) {
    float used = gap * (float)(n - 1);
    int open = 0;
    for (int i = 0; i < n; i++) in[i] > 0 ? (used += in[i]) : (float)open++;
    for (int i = 0; i < n; i++) out[i] = in[i] > 0 ? K_MIN(in[i], w) : K_MAX((w - used) / (float)open, 0);
}

static void next_line(Flow *f) {
    f->row_x = f->x;
    f->row_y += f->row_h + (f->row_h > 0 ? TIGHT : 0);
    f->row_h = 0;
}

/* Place for a control. `want` is its natural width in a row, 0 = the rest. */
static R place(Flow *f, float h, float want) {
    if (!f->in_row) {
        R r = r_make(f->x, f->y, f->w, h);
        f->y += h + GAP;
        return r;
    }
    h = K_MAX(h, ROW);
    if (f->widths) {
        if (f->item == f->widths) next_line(f), f->item = 0;
        want = f->cells[f->item++];
    } else {
        float left = f->x + f->w - f->row_x;
        if (f->row_x > f->x && (want > 0 ? want : 80) > left + 0.5f) next_line(f), left = f->w;
        want = want > 0 ? K_MIN(want, left) : left;
    }
    R r = r_make(f->row_x, f->row_y, want, h);
    f->row_x += want + TIGHT;
    f->row_h = K_MAX(f->row_h, h);
    return r;
}

/* What can be pressed has a margin of its own: in a group it goes outside, so
 * that all the texts start at the same place. */
static R outwards(const Flow *f, R r, float by) {
    if (!f->in_group || r.x > f->x) return r;
    r.x -= by, r.w += f->in_row ? by : 2 * by;
    return r;
}

/* Far from what is seen nothing has to be drawn, nor can it be used. */
static int away(R r) {
    R c = ui_clip();
    return r.y > c.y + c.h + 800 || r.y + r.h < c.y - 800;
}

static void row_end(void *c) {
    Flow *f = c;
    if (!f->in_row) return;
    f->in_row = 0;
    f->y = f->row_y + f->row_h + (f->row_h > 0 ? GAP : 0);
}

static void row_begin(void *c, const float *widths, int n) {
    Flow *f = c;
    row_end(c);
    f->in_row = 1;
    f->item = 0;
    f->widths = widths ? K_CLAMP(n, 0, MAX_ROW) : 0;
    if (f->widths) share(widths, f->cells, f->widths, f->w, TIGHT);
    f->row_x = f->x, f->row_y = f->y, f->row_h = 0;
}

/* "Label##id" shows "Label" and is identified by the whole string. */
static u32 ident(const Flow *f, const char *label, char *shown, size_t size) {
    k_strlcpy(shown, label ? label : "", size);
    char *mark = strstr(shown, "##");
    if (mark) *mark = 0;
    return ui_id(label ? label : "", (int)f->seed);
}

/* ---- text ---- */

/* Wrapping long texts is what costs most in a long list, so heights are kept. */
static float text_height(float w, const char *s, UiFont font, int lines) {
    static struct { u64 key; float h; } known[4096];
    struct { float w, size; int lines, weight; } how = {w, font.size, lines, font.weight};
    u64 key = k_hash(s, strlen(s), k_hash(&how, sizeof(how), (u64)(ui.scale * 100))) | 1;
    int i = (int)(key >> 20 & (K_COUNT(known) - 1));
    if (known[i].key != key) known[i].key = key, known[i].h = ui_text_measure(w, s, font, lines);
    return known[i].h;
}

static void paragraph(Flow *f, const char *t, UiFont font, u32 color) {
    t = t ? t : "";
    if (f->in_row) {
        ui_text(place(f, ROW, ceilf(ui_text_width(t, font)) + 4), t, font, color, UI_LEFT);
        return;
    }
    R r = place(f, text_height(f->w, t, font, 0), 0);
    if (!away(r)) ui_text_wrap(r, t, font, color, 0);
}
static void heading(void *c, const char *t) {
    t = t ? t : "";
    ui_text(place(c, 26, ceilf(ui_text_width(t, FONT_HEADING)) + 4), t, FONT_HEADING, theme.text, UI_LEFT);
}
static void text(void *c, const char *t) { paragraph(c, t, FONT_BODY, theme.text); }
static void muted(void *c, const char *t) { paragraph(c, t, FONT_SMALL, theme.muted); }

static void space(void *c, float h) {
    Flow *f = c;
    h = K_CLAMP(h, 0, 1000);
    if (f->in_row && f->widths) f->item < f->widths ? (void)place(f, ROW, 0) : (void)0; /* an empty cell */
    else if (f->in_row) f->row_x += h;
    else f->y += h;
}

static int passage(void *c, const char *name, const char *t, int lines) {
    Flow *f = c;
    float h = 0;
    t = t ? t : "";
    if (f->in_row) row_end(c);
    R r = outwards(f, place(f, text_height(f->w - (f->in_group ? 0 : 16), t, FONT_BODY, lines) + 8, 0), 8);
    if (away(r)) return 0;
    int click = ui_click(ui_id(name ? name : t, (int)f->seed), r, &h);
    ui_fill(r, ui_alpha(theme.hover, h), 7);
    ui_text_wrap(r_inset(r, 8, 4), t, FONT_BODY, theme.text, lines);
    return click;
}

/* ---- containers ---- */

static void group_begin(void *c) {
    Flow *f = c;
    if (f->in_group) return;
    row_end(c);
    f->back = ui_fill_open(r_make(f->x, f->y, f->w, 0), f->ground, 12);
    f->group_y = f->y;
    f->in_group = 1;
    f->mark = 0;
    f->x += 14, f->w -= 28, f->y += 14;
}

static void group_end(void *c) {
    Flow *f = c;
    if (!f->in_group) return;
    row_end(c);
    f->x -= 14, f->w += 28, f->y += 14 - GAP;
    ui_fill_close(f->back, f->y - f->group_y);
    if (f->mark) ui_fill(r_make(f->x + 3, f->group_y + 12, 3, f->y - f->group_y - 24), f->mark, 2);
    f->y += GAP;
    f->in_group = 0;
}

static void group_color(void *c, uint32_t argb) { ((Flow *)c)->mark = argb; }

static UiScroll *scroll_of(u32 id) {
    static struct { u32 id; double used; UiScroll s; } known[64];
    int k = 0;
    for (int i = 0; i < K_COUNT(known); i++) {
        if (known[i].id == id) return known[i].used = ui.time, &known[i].s;
        if (known[i].used < known[k].used) k = i;
    }
    memset(&known[k], 0, sizeof(known[k]));
    known[k].id = id;
    known[k].used = ui.time;
    return &known[k].s;
}

static void scroll_end(void *c) {
    Flow *f = c;
    if (!f->scroll) return;
    group_end(c);
    row_end(c);
    ui_scroll_end(f->scroll_id, f->scroll_r, f->scroll, K_MAX(f->y - f->scroll_top - GAP, 0));
    f->scroll = NULL;
    f->w = f->scroll_w;
    f->y = f->scroll_r.y + f->scroll_r.h + GAP;
}

static void scroll_begin(void *c, const char *name, float h) {
    Flow *f = c;
    group_end(c);
    row_end(c);
    scroll_end(c);
    f->scroll_id = ui_id(name ? name : "", (int)f->seed);
    f->scroll = scroll_of(f->scroll_id);
    f->scroll_r = r_make(f->x, f->y, f->w, h > 0 ? K_MAX(h, 60) : K_MAX(f->bottom - f->y - GAP, 160));
    f->scroll_w = f->w;
    ui_scroll_begin(f->scroll_id, f->scroll_r, f->scroll);
    f->w -= 16; /* the bar */
    f->y = f->scroll_top = f->scroll_r.y - f->scroll->y;
}

static void column_close(Flow *f) {
    scroll_end(f);
    group_end(f);
    row_end(f);
    f->columns_end = K_MAX(f->columns_end, f->y);
}

static void column_open(Flow *f) {
    f->x = f->column_x;
    f->y = f->columns_y;
    f->w = f->column_w[f->column];
    f->column_x += f->w + COLUMN;
}

static void columns_end(void *c) {
    Flow *f = c;
    if (!f->columns) return;
    column_close(f);
    f->columns = 0;
    f->x = f->columns_x, f->w = f->columns_w, f->y = f->columns_end;
}

static void columns_begin(void *c, const float *widths, int n) {
    Flow *f = c;
    if (!widths || n < 1) return;
    columns_end(c);
    row_end(c);
    f->columns = K_MIN(n, MAX_COLUMNS);
    f->column = 0;
    f->columns_x = f->column_x = f->x;
    f->columns_w = f->w;
    f->columns_y = f->columns_end = f->y;
    share(widths, f->column_w, f->columns, f->w, COLUMN);
    column_open(f);
}

static void column_next(void *c) {
    Flow *f = c;
    if (f->column + 1 >= f->columns) return;
    column_close(f);
    f->column++;
    column_open(f);
}

/* ---- controls ---- */

static int button(void *c, const char *label) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    float w = ui_button_width(s);
    R r = place(c, ROW, w);
    if (!((Flow *)c)->in_row) r.w = K_MIN(w, r.w);
    return away(r) ? 0 : ui_button(id, r, s, BTN_NORMAL, 1);
}

static int icon_button(void *c, const char *name, const char *svg, const char *tip, int selected) {
    R r = place(c, ROW, ROW);
    r.x += K_MAX(r.w - ROW, 0) / 2, r.w = K_MIN(r.w, ROW);
    return away(r) || !svg ? 0 : ui_icon_button(ui_id(name ? name : svg, (int)((Flow *)c)->seed), r, svg, tip, selected);
}

static int list_item(void *c, const char *title, const char *detail, int selected) {
    char s[256];
    float h;
    u32 id = ident(c, title, s, sizeof(s));
    Flow *f = c;
    R r = outwards(f, place(c, detail && *detail ? 50 : ROW, 0), 10);
    if (!f->in_row) f->y -= GAP - 2; /* items of a list sit close together */
    if (away(r)) return 0;
    int click = ui_click(id, r, &h);
    ui_fill(r, selected ? theme.accent_soft : ui_alpha(theme.hover, h), 8);
    r = r_inset(r, 10, 4);
    if (detail && *detail) {
        ui_text(r_top(&r, r.h / 2), s, FONT_BODY, selected ? theme.accent : theme.text, UI_LEFT);
        ui_text(r, detail, FONT_SMALL, theme.muted, UI_LEFT);
    } else {
        ui_text(r, s, FONT_BODY, selected ? theme.accent : theme.text, UI_LEFT);
    }
    return click;
}

static int toggle(void *c, const char *label, int *on) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    R r = place(c, ROW, ceilf(ui_text_width(s, FONT_BODY)) + 60), t = r_right(&r, 48);
    ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    return on ? ui_toggle(id, t, on) : 0;
}

static int choice(void *c, const char *label, const char *const *options, int n, int *index) {
    char s[160];
    Flow *f = c;
    float w = 6;
    u32 id = ident(c, label, s, sizeof(s));
    if (!options || !index || n < 1) return 0;
    n = K_MIN(n, 8);
    for (int i = 0; i < n; i++) w = K_MAX(w, ceilf(ui_text_width(options[i], FONT_BODY)) + 26);
    if (*s && !f->in_row) {
        ui_text(place(c, 20, 0), s, FONT_BODY, theme.text, UI_LEFT);
        f->y -= 4;
    }
    return ui_segments(id, place(c, ROW, w * (float)n), options, n, index);
}

static int number(void *c, const char *label, float *v, float min, float max, float step) {
    char s[160], t[32];
    u32 id = ident(c, label, s, sizeof(s));
    R r = place(c, ROW, ceilf(ui_text_width(s, FONT_BODY)) + 2 * ROW + 70);
    float old = v ? *v : 0;
    if (!v) return 0;
    if (ui_icon_button(id + 1, r_right(&r, ROW), ICON_PLUS, NULL, 0)) *v = K_MIN(*v + step, max);
    snprintf(t, sizeof(t), "%g", *v);
    ui_text(r_right(&r, 56), t, FONT_STRONG, theme.text, UI_CENTER);
    if (ui_icon_button(id + 2, r_right(&r, ROW), ICON_MINUS, NULL, 0)) *v = K_MAX(*v - step, min);
    ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    return *v != old;
}

static int slider(void *c, const char *label, float *v, float min, float max) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    float w = *s ? ceilf(ui_text_width(s, FONT_BODY)) + 8 : 0;
    R r = place(c, ROW, w + 116);
    if (!v || max <= min) return 0;
    if (*s) ui_text(r_left(&r, K_MIN(((Flow *)c)->in_row ? w : r.w * 0.38f, r.w)), s, FONT_BODY, theme.text, UI_LEFT);
    return ui_slider(id, r, v, min, max);
}

static int text_field(void *c, const char *label, char *buf, int size) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    return buf && size > 1 ? ui_text_field(id, place(c, ROW, 0), buf, size, s, NULL) : 0;
}

static int text_area(void *c, const char *label, char *buf, int size, int lines) {
    char s[160];
    Flow *f = c;
    u32 id = ident(c, label, s, sizeof(s));
    if (!buf || size < 2) return 0;
    float line = ui_line_height(FONT_BODY), least = (float)K_CLAMP(lines, 1, 40) * line + 20;
    float w = f->in_row && f->widths ? f->cells[f->item % f->widths] : f->w;
    return ui_text_area(id, place(c, K_CLAMP(ui_text_area_height(w, buf), least, 3 * least - 40), 0), buf, size, s);
}

static int color(void *c, const char *label, const uint32_t *argb, int n, int *index) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    float all = (float)n * 34;
    R r = place(c, ROW, all + (*s ? ceilf(ui_text_width(s, FONT_BODY)) + 8 : 0)), in = *s ? r_right(&r, all) : r;
    int changed = 0;
    if (*s) ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    for (int i = 0; i < n && argb && index; i++) {
        float h;
        R q = r_center(r_left(&in, 34), 24, 24);
        if (ui_click(id + (u32)i * 131u, q, &h) && *index != i) *index = i, changed = 1;
        if (*index == i) ui_fill(r_inset(q, -4, -4), theme.active, 16);
        ui_fill(r_inset(q, -h, -h), argb[i] | 0xFF000000u, 13);
    }
    return changed;
}

static int key(void *c, int vk, int mods) { return (void)c, ui_key(vk, mods); }
static void focus(void *c, const char *label) { ui_focus(ui_id(label ? label : "", (int)((Flow *)c)->seed)); }

float ext_ui_run(u32 seed, R r, u32 ground, void (*build)(void *, const RidaUi *), void *user) {
    Flow f;
    memset(&f, 0, sizeof(f));
    f.seed = seed, f.ground = ground;
    f.x = r.x, f.y = r.y, f.w = r.w;
    f.bottom = r.y + r.h;
    RidaUi u = {sizeof(RidaUi), &f, r.w, heading, text, muted, group_begin, group_end, space, button, list_item, toggle, choice,
                number, text_field, color, r.h, row_begin, row_end, columns_begin, column_next, columns_end, scroll_begin, scroll_end,
                group_color, icon_button, slider, text_area, passage, key, focus};
    build(user, &u);
    columns_end(&f);
    scroll_end(&f);
    group_end(&f);
    row_end(&f);
    return f.y - r.y;
}
