#include "addons/ext_ui.h"

#include "ui/icon.h"

#include <math.h>
#include <stdio.h>

#define GAP 10.0f
#define ROW 36.0f

typedef struct Flow {
    u32 seed;
    float x, y, w;
    int in_group;
    float group_y;
    /* Height of each group in the previous frame: its background has to be
     * drawn before its contents say how tall it is. */
    int group;
} Flow;

static struct { u32 id; float h; } heights[256];

static float *group_height(u32 id) {
    u32 i = id % K_COUNT(heights);
    if (heights[i].id != id) heights[i].id = id, heights[i].h = 0;
    return &heights[i].h;
}

static R row(Flow *f, float h) {
    R r = r_make(f->x, f->y, f->w, h);
    f->y += h + GAP;
    return r;
}

/* "Label##id" shows "Label" and is identified by the whole string. */
static u32 ident(const Flow *f, const char *label, char *shown, size_t size) {
    k_strlcpy(shown, label ? label : "", size);
    char *mark = strstr(shown, "##");
    if (mark) *mark = 0;
    return ui_id(label ? label : "", (int)f->seed);
}

static void heading(void *c, const char *t) { ui_text(row(c, 26), t, FONT_HEADING, theme.text, UI_LEFT); }

static void paragraph(Flow *f, const char *t, UiFont font, u32 color) {
    f->y += ui_text_wrap(r_make(f->x, f->y, f->w, 0), t ? t : "", font, color, 0) + GAP;
}
static void text(void *c, const char *t) { paragraph(c, t, FONT_BODY, theme.text); }
static void muted(void *c, const char *t) { paragraph(c, t, FONT_SMALL, theme.muted); }
static void space(void *c, float h) { ((Flow *)c)->y += K_CLAMP(h, 0, 1000); }

static void group_begin(void *c) {
    Flow *f = c;
    if (f->in_group) return;
    float *h = group_height(f->seed * 31 + (u32)f->group + 1);
    ui_fill(r_make(f->x, f->y, f->w, *h), theme.raised, 12);
    f->group_y = f->y;
    f->in_group = 1;
    f->x += 14, f->w -= 28, f->y += 14;
}

static void group_end(void *c) {
    Flow *f = c;
    if (!f->in_group) return;
    float *h = group_height(f->seed * 31 + (u32)f->group + 1);
    f->x -= 14, f->w += 28, f->y += 14 - GAP;
    if (fabsf(*h - (f->y - f->group_y)) > 0.5f) {
        *h = f->y - f->group_y;
        ui.animating = 1;
    }
    f->y += GAP;
    f->in_group = 0;
    f->group++;
}

static int button(void *c, const char *label) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    R r = row(c, ROW);
    r.w = K_MIN(ui_button_width(s), r.w);
    return ui_button(id, r, s, BTN_NORMAL, 1);
}

static int list_item(void *c, const char *title, const char *detail, int selected) {
    char s[256];
    float h;
    u32 id = ident(c, title, s, sizeof(s));
    Flow *f = c;
    R r = row(c, detail && *detail ? 50 : ROW);
    f->y -= GAP - 2; /* items of a list sit close together */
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
    R r = row(c, ROW), t = r_right(&r, 48);
    ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    return on ? ui_toggle(id, t, on) : 0;
}

static int choice(void *c, const char *label, const char *const *options, int n, int *index) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    if (!options || !index || n < 1) return 0;
    if (*s) {
        ui_text(row(c, 20), s, FONT_BODY, theme.text, UI_LEFT);
        ((Flow *)c)->y -= 4;
    }
    return ui_segments(id, row(c, ROW), options, K_MIN(n, 8), index);
}

static int number(void *c, const char *label, float *v, float min, float max, float step) {
    char s[160], t[32];
    u32 id = ident(c, label, s, sizeof(s));
    R r = row(c, ROW);
    float old = v ? *v : 0;
    if (!v) return 0;
    if (ui_icon_button(id + 1, r_right(&r, ROW), ICON_PLUS, NULL, 0)) *v = K_MIN(*v + step, max);
    snprintf(t, sizeof(t), "%g", *v);
    ui_text(r_right(&r, 56), t, FONT_STRONG, theme.text, UI_CENTER);
    if (ui_icon_button(id + 2, r_right(&r, ROW), ICON_MINUS, NULL, 0)) *v = K_MAX(*v - step, min);
    ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    return *v != old;
}

static int text_field(void *c, const char *label, char *buf, int size) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    return buf && size > 1 ? ui_text_field(id, row(c, ROW), buf, size, s, NULL) : 0;
}

static int color(void *c, const char *label, const uint32_t *argb, int n, int *index) {
    char s[160];
    u32 id = ident(c, label, s, sizeof(s));
    R r = row(c, ROW), in = r_right(&r, (float)n * 34);
    int changed = 0;
    ui_text(r, s, FONT_BODY, theme.text, UI_LEFT);
    for (int i = 0; i < n && argb && index; i++) {
        float h;
        R q = r_center(r_left(&in, 34), 24, 24);
        if (ui_click(id + (u32)i * 131u, q, &h) && *index != i) *index = i, changed = 1;
        if (*index == i) ui_fill(r_inset(q, -4, -4), theme.active, 16);
        ui_fill(r_inset(q, -h, -h), argb[i] | 0xFF000000u, 13);
    }
    return changed;
}

float ext_ui_run(u32 seed, R r, void (*build)(void *, const RidaUi *), void *user) {
    Flow f = {seed, r.x, r.y, r.w, 0, 0, 0};
    RidaUi u = {sizeof(RidaUi), &f, r.w, heading, text, muted, group_begin, group_end, space, button, list_item, toggle, choice,
                number, text_field, color};
    build(user, &u);
    group_end(&f);
    return f.y - r.y;
}
