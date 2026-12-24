#include "core/i18n.h"
#include "platform/shell.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "ui/parts.h"

#include <math.h>
#include <stdio.h>

/* ---- clicking and keyboard focus ---- */

static int keyboard_nav; /* focus is only shown to those who use Tab */
static u32 tab_prev, tab_first;
static int tab_take_next;

void ui_tab_stop(u32 id) {
    if (ui.blocked) return;
    if (!tab_first) tab_first = id;
    if (tab_take_next) {
        ui.focus = id;
        tab_take_next = 0;
    } else if (ui.focus == id && ui_key(VK_TAB, 0)) {
        tab_take_next = 1;
        keyboard_nav = 1;
        ui_redraw();
    } else if (ui.focus == id && ui_key(VK_TAB, 2) && tab_prev) {
        ui.focus = tab_prev;
        ui_redraw();
    }
    tab_prev = id;
}

static void focus_mark(u32 id, R r, float radius) {
    if (keyboard_nav && ui.focus == id) ui_fill(r_inset(r, -3, -3), theme.accent_soft, radius + 3);
}

int ui_click(u32 id, R r, float *hover) {
    R c = ui_clip();
    int inside = !ui.blocked && r_has(r, ui.mx, ui.my) && r_has(c, ui.mx, ui.my), click = 0;
    if (inside && (!ui.active || ui.active == id)) {
        ui.hot = id;
        ui.cursor = UI_CURSOR_HAND;
        if (ui.pressed) {
            ui.active = id;
            ui.focus = id;
            keyboard_nav = 0;
        }
    }
    if (ui.released && ui.active == id && inside) click = 1;
    if (hover) *hover = ui_anim(id, inside && (!ui.active || ui.active == id) ? 1.0f : 0.0f, 22);
    if (keyboard_nav && ui.focus == id && (ui_key(VK_RETURN, 0) || ui_key(VK_SPACE, 0))) click = 1;
    return click;
}

void ui_focus(u32 id) { ui.focus = id; }

/* ---- buttons ---- */

float ui_button_width(const char *label) { return ceilf(ui_text_width(label, FONT_STRONG)) + 36; }

int ui_button(u32 id, R r, const char *label, BtnStyle style, int enabled) {
    float h = 0;
    int click = 0;
    if (enabled) {
        ui_tab_stop(id);
        click = ui_click(id, r, &h);
        focus_mark(id, r, 9);
    }
    u32 bg, fg;
    if (style == BTN_PRIMARY) bg = ui_mix(theme.accent, theme.accent_hover, h), fg = theme.on_accent;
    else if (style == BTN_QUIET) bg = ui_alpha(theme.hover, h), fg = ui_mix(theme.muted, theme.text, h);
    else bg = ui_mix(theme.hover, theme.active, h), fg = theme.text;
    if (!enabled) bg = ui_alpha(bg, 0.4f), fg = ui_alpha(fg, 0.5f);
    ui_fill(r, bg, 9);
    ui_text(r_inset(r, 8, 0), label, FONT_STRONG, fg, UI_CENTER);
    return click;
}

int ui_icon_button(u32 id, R r, const char *icon, const char *tip, int selected) {
    float h;
    ui_tab_stop(id);
    int click = ui_click(id, r, &h);
    focus_mark(id, r, 8);
    ui_fill(r, selected ? theme.accent_soft : ui_alpha(theme.hover, h), 8);
    ui_icon(r, icon, 20, selected ? theme.accent : ui_mix(theme.muted, theme.text, h));
    if (tip && ui.hot == id) ui_tooltip(r, tip);
    return click;
}

int ui_toggle(u32 id, R r, int *on) {
    float h;
    R t = r_center(r, 40, 22);
    ui_tab_stop(id);
    int click = ui_click(id, t, &h);
    if (click) *on = !*on;
    focus_mark(id, t, 11);
    float v = ui_anim(id ^ 0x5bd1e995u, *on ? 1.0f : 0.0f, 20);
    ui_fill(t, ui_mix(ui_mix(theme.active, theme.muted, h * 0.3f), theme.accent, v), 11);
    ui_fill(r_make(t.x + 3 + 18 * v, t.y + 3, 16, 16), ui_mix(theme.text, theme.on_accent, v), 8);
    return click;
}

int ui_slider(u32 id, R r, float *v, float min, float max) {
    float h, old = *v;
    R t = r_center(r, r.w - 16, 4);
    ui_tab_stop(id);
    ui_click(id, r, &h);
    if (ui.active == id && (ui.down || ui.released)) *v = min + (max - min) * K_CLAMP((ui.mx - t.x) / t.w, 0, 1);
    if (ui.focus == id && ui_key(VK_LEFT, 0)) *v -= (max - min) / 20;
    if (ui.focus == id && ui_key(VK_RIGHT, 0)) *v += (max - min) / 20;
    *v = K_CLAMP(*v, min, max);
    float at = t.w * (*v - min) / (max - min), k = 7 + h;
    ui_fill(t, theme.active, 2);
    ui_fill(r_make(t.x, t.y, at, t.h), theme.accent, 2);
    R knob = r_make(t.x + at - k, t.y + 2 - k, 2 * k, 2 * k);
    focus_mark(id, knob, k);
    ui_fill(knob, ui_mix(theme.accent, theme.accent_hover, h), k);
    return *v != old;
}

int ui_segments(u32 id, R r, const char *const *labels, int n, int *index) {
    int changed = 0;
    ui_fill(r, theme.active, 9);
    float w = r.w / (float)K_MAX(n, 1);
    for (int i = 0; i < n; i++) {
        R s = r_inset(r_make(r.x + w * (float)i, r.y, w, r.h), 3, 3);
        float h;
        u32 k = id + (u32)i * 7919u;
        ui_tab_stop(k);
        if (ui_click(k, s, &h) && *index != i) {
            *index = i;
            changed = 1;
        }
        focus_mark(k, s, 7);
        if (i == *index) ui_fill(s, theme.accent, 7);
        else ui_fill(s, ui_alpha(theme.raised, h), 7);
        ui_text(r_inset(s, 6, 0), labels[i], FONT_BODY, i == *index ? theme.on_accent : theme.text, UI_CENTER);
    }
    return changed;
}

/* ---- text field ---- */

#define UNDO 24
typedef struct Snap { char s[640]; int caret, anchor; } Snap; /* the longest field there is has 600 */
static struct { Snap v[UNDO]; int n, at; double last; } undo; /* at: how many of them are applied */

typedef struct Edit { u32 id; int caret, anchor; float scroll; } Edit;
static Edit edit;

static int prev_char(const char *s, int i) {
    if (i > 0) i--;
    while (i > 0 && ((u8)s[i] & 0xC0) == 0x80) i--;
    return i;
}
static int next_char(const char *s, int i) {
    if (s[i]) i++;
    while (((u8)s[i] & 0xC0) == 0x80) i++;
    return i;
}

static void undo_mark(const char *s, int join) {
    int same = join && undo.at && undo.at == undo.n && ui.time - undo.last < 1;
    undo.last = ui.time;
    if (same) return;
    if (undo.at == UNDO) memmove(undo.v, undo.v + 1, sizeof(Snap) * (UNDO - 1)), undo.at--;
    Snap *k = &undo.v[undo.at++];
    k_strlcpy(k->s, s, sizeof(k->s));
    k->caret = edit.caret, k->anchor = edit.anchor;
    undo.n = undo.at;
}

/* What is there now changes places with what was kept. */
static int undo_go(char *buf, int size, int by) {
    static char now[640];
    if (by < 0 ? !undo.at : undo.at == undo.n) return 0;
    Snap *k = &undo.v[by < 0 ? --undo.at : undo.at++];
    int c = edit.caret, a = edit.anchor;
    k_strlcpy(now, buf, sizeof(now));
    k_strlcpy(buf, k->s, (size_t)size);
    edit.caret = k->caret, edit.anchor = k->anchor;
    k_strlcpy(k->s, now, sizeof(k->s));
    k->caret = c, k->anchor = a;
    undo.last = 0;
    return 1;
}

static void edit_copy(const char *buf) {
    int a = K_MIN(edit.caret, edit.anchor), b = K_MAX(edit.caret, edit.anchor);
    if (a == b) return;
    char *t = k_strndup(buf + a, (size_t)(b - a));
    clipboard_set(t);
    k_free(t);
}

static void edit_replace(char *buf, int size, const char *with) {
    int a = K_MIN(edit.caret, edit.anchor), b = K_MAX(edit.caret, edit.anchor), len = (int)strlen(buf), n = (int)strlen(with);
    if (len - (b - a) + n >= size) return;
    memmove(buf + a + n, buf + b, (size_t)(len - b + 1));
    memcpy(buf + a, with, (size_t)n);
    edit.caret = edit.anchor = a + n;
}

static int hit(const char *buf, float x) {
    int i = 0;
    while (buf[i]) {
        int n = next_char(buf, i);
        float a = ui_text_width_n(buf, (size_t)i, FONT_BODY), b = ui_text_width_n(buf, (size_t)n, FONT_BODY);
        if (x < (a + b) / 2) break;
        i = n;
    }
    return i;
}

static void clipboard_text(char *out, int size) {
    char *s = clipboard_get();
    k_strlcpy(out, s, (size_t)size);
    for (char *p = out; *p; p++)
        if ((u8)*p < 32) *p = ' ';
    k_free(s);
}

int ui_text_field(u32 id, R r, char *buf, int size, const char *hint, const char *icon) {
    float h;
    int changed = 0, len = (int)strlen(buf);
    ui_tab_stop(id);
    ui_click(id, r, &h);
    int focus = ui.focus == id;
    R in = r_inset(r, 12, 0);
    ui_fill(r, focus ? theme.active : ui_mix(theme.hover, theme.active, h * 0.5f), 9);
    if (icon) {
        ui_icon(r_left(&in, 20), icon, 17, focus ? theme.accent : theme.muted);
        r_left(&in, 8);
    }
    if (ui.hot == id) ui.cursor = UI_CURSOR_TEXT;
    if (ui.right_pressed && ui.hot == id) {
        int chosen = edit.id == id && focus && edit.caret != edit.anchor;
        ui.focus = id;
        edit_menu(chosen);
    }
    if (focus) {
        if (edit.id != id) {
            undo.n = undo.at = 0;
            edit.id = id;
            edit.anchor = 0;
            edit.caret = len;
            edit.scroll = 0;
        }
        edit.caret = K_MIN(edit.caret, len);
        edit.anchor = K_MIN(edit.anchor, len);
        if (ui.active == id && ui.down && ui.mx >= 0) {
            edit.caret = hit(buf, ui.mx - in.x + edit.scroll);
            if (ui.pressed && !ui.shift) edit.anchor = edit.caret;
            if (ui.pressed && ui.clicks == 2) { /* a word; a third click, all of it */
                if (edit.caret && buf[edit.caret - 1] != ' ') edit.anchor = word_before(buf, edit.caret);
                while (buf[edit.caret] && buf[edit.caret] != ' ') edit.caret = next_char(buf, edit.caret);
                ui.active = 0;
            } else if (ui.pressed && ui.clicks > 2) {
                edit.anchor = 0, edit.caret = len;
                ui.active = 0;
            }
        }
        for (int m = 0; m < 4; m++) { /* Ctrl moves by words, Shift selects */
            int moved = 1, some = edit.caret != edit.anchor && m == 0;
            if (ui_key(VK_LEFT, m)) edit.caret = m & 1 ? word_before(buf, edit.caret) : some ? K_MIN(edit.caret, edit.anchor) : prev_char(buf, edit.caret);
            else if (ui_key(VK_RIGHT, m)) edit.caret = m & 1 ? word_after(buf, edit.caret) : some ? K_MAX(edit.caret, edit.anchor) : next_char(buf, edit.caret);
            else if (ui_key(VK_HOME, m)) edit.caret = 0;
            else if (ui_key(VK_END, m)) edit.caret = len;
            else moved = 0;
            if (moved && !(m & 2)) edit.anchor = edit.caret;
        }
        if (ui_key('A', 1)) edit.anchor = 0, edit.caret = len;
        if (ui_key('C', 1) || ui_key(VK_INSERT, 1)) edit_copy(buf);
        if (ui_key('X', 1) && edit.caret != edit.anchor) {
            edit_copy(buf);
            undo_mark(buf, 0);
            edit_replace(buf, size, "");
            changed = 1;
        }
        for (int m = 0; m < 2; m++) {
            int back = ui_key(VK_BACK, m), del = !back && ui_key(VK_DELETE, m);
            if (!back && !del) continue;
            undo_mark(buf, 1);
            if (edit.caret == edit.anchor) edit.anchor = back ? (m ? word_before : prev_char)(buf, edit.caret) : (m ? word_after : next_char)(buf, edit.caret);
            edit_replace(buf, size, "");
            changed = 1;
        }
        if (ui_key('Z', 1)) changed |= undo_go(buf, size, -1);
        if (ui_key('Y', 1) || ui_key('Z', 3)) changed |= undo_go(buf, size, 1);
        if (ui_key('V', 1) || ui_key(VK_INSERT, 2)) {
            undo_mark(buf, 0);
            char clip[512];
            clipboard_text(clip, sizeof(clip));
            edit_replace(buf, size, clip);
            changed = 1;
        }
        for (int i = 0; i < ui.nchars && !ui.blocked; i++) {
            char t[5] = {0};
            if (ui.chars[i] < 32 || ui.chars[i] == 127) continue;
            undo_mark(buf, edit.caret == edit.anchor && ui.chars[i] != ' ');
            k_utf8_put(t, ui.chars[i]);
            edit_replace(buf, size, t);
            changed = 1;
        }
        if (!ui.blocked) ui.nchars = 0;
        len = (int)strlen(buf);
        edit.caret = K_MIN(edit.caret, len);
        edit.anchor = K_MIN(edit.anchor, len);
    }
    ui_clip_push(in);
    if (focus) {
        float cx = ui_text_width_n(buf, (size_t)edit.caret, FONT_BODY), ax = ui_text_width_n(buf, (size_t)edit.anchor, FONT_BODY);
        if (cx - edit.scroll > in.w - 2) edit.scroll = cx - in.w + 2;
        if (cx < edit.scroll) edit.scroll = cx;
        float x = in.x - edit.scroll, mid = r.y + r.h / 2;
        if (cx != ax) ui_fill(r_make(x + K_MIN(cx, ax), mid - 9, fabsf(cx - ax), 18), theme.selection, 3);
        if (fmod(ui.time, 1.06) < 0.53) ui_fill(r_make(x + cx, mid - 9, 1.5f, 18), theme.accent, 0);
        ui.animating = 1; /* the caret blinks */
    }
    R line = in;
    line.x -= focus ? edit.scroll : 0;
    line.w = 1e5f;
    if (*buf) ui_text(line, buf, FONT_BODY, theme.text, UI_LEFT);
    else ui_text(in, hint, FONT_BODY, theme.muted, UI_LEFT);
    ui_clip_pop();
    return changed;
}

int ui_keys_taken(void) { return ui.focus && (keyboard_nav || ui_typing()); }
int ui_typing(void) { return ui.focus && (ui.focus == edit.id || ui.focus == ui_area); }

/* ---- feedback ---- */

void ui_spinner(R r, u32 color) {
    ui.animating = 1;
    for (int i = 0; i < 8; i++) {
        double a = i * K_PI / 4;
        float age = fmodf((float)(ui.time * 1.1) * 8 - (float)i + 800, 8) / 8;
        float x = r.x + r.w / 2 + (float)cos(a) * 8, y = r.y + r.h / 2 + (float)sin(a) * 8;
        ui_fill(r_make(x - 1.75f, y - 1.75f, 3.5f, 3.5f), ui_alpha(color, 1 - age * 0.85f), 1.75f);
    }
}

void ui_progress(R r, float v) {
    ui_fill(r, theme.active, r.h / 2);
    r.w *= K_CLAMP(v, 0, 1);
    if (r.w >= r.h) ui_fill(r, theme.accent, r.h / 2);
}

/* Overlays are remembered and drawn last, by ui_overlays. */
static struct { R anchor; char text[160]; double since; u32 id; int asked; } tip; /* asked: for this frame */
static struct {
    char text[240], label[60];
    double until;
    int fresh;
    R place;  /* where it was in the last frame, if it has buttons */
    void (*fn)(void *user);
    void *user;
} toast;

void ui_tooltip(R anchor, const char *text) {
    u32 id = ui.hot;
    if (tip.id != id) {
        tip.id = id;
        tip.since = ui.time;
    }
    tip.asked = 1;
    tip.anchor = anchor;
    k_strlcpy(tip.text, text, sizeof(tip.text));
}

void ui_toast(const char *text) {
    k_strlcpy(toast.text, text, sizeof(toast.text));
    toast.fresh = 1; /* its time counts from the first frame it is in */
    toast.fn = NULL;
    toast.place.w = 0;
    ui_redraw();
}

void ui_toast_offer(const char *text, const char *label, void (*fn)(void *), void *user) {
    ui_toast(text);
    k_strlcpy(toast.label, label, sizeof(toast.label));
    toast.fn = fn, toast.user = user;
}

int ui_toast_shown(void) { return toast.fresh || toast.until > ui.time; }

int toast_over(void) { return toast.fn && toast.until > ui.time && r_has(toast.place, ui.mx, ui.my); }

static void message(void) {
    if (toast.fresh) toast.until = ui.time + (toast.fn ? 7 : 3.5), toast.fresh = 0;
    if (toast.until <= ui.time) {
        toast.fn = NULL;
        return;
    }
    float bw = toast.fn ? ui_button_width(toast.label) - 8 : 0, cross = toast.fn ? 34 : 0;
    float w = K_MIN(ui_text_width(toast.text, FONT_BODY) + 40 + bw + cross, ui.w - 40);
    if (toast_over()) toast.until = K_MAX(toast.until, ui.time + 2); /* somebody is about to press */
    float left = (float)(toast.until - ui.time), a = K_CLAMP(left / 0.25f, 0, 1);
    R r = r_make((ui.w - w) / 2, ui.h - 124, w, 42);
    ui_shadow(r, 12, 18, 0.4f * a);
    ui_fill(r, ui_alpha(theme.active, a), 12);
    ui.animating = 1;
    if (toast.fn) {
        float h;
        toast.place = r;
        R in = r_inset(r, 5, 5), x = r_right(&in, cross - 2), b = (r_right(&in, 2), r_right(&in, bw));
        int close = ui_click(ui_id("toast.close", 0), x, &h);
        ui_fill(x, ui_alpha(theme.text, 0.1f * h * a), 8);
        ui_icon(x, ICON_CLOSE, 17, ui_alpha(ui_mix(theme.muted, theme.text, h), a));
        if (h > 0) ui_tooltip(x, T(CLOSE));
        int click = ui_click(ui_id("toast", 0), b, &h);
        ui_fill(b, ui_alpha(theme.accent, 0.18f * h * a), 8);
        ui_text(b, toast.label, FONT_STRONG, ui_alpha(theme.accent, a), UI_CENTER);
        r.w -= bw + cross;
        if (close) {
            toast.fn = NULL;
            toast.until = 0;
            ui_redraw();
            return;
        }
        if (click) {
            void (*fn)(void *) = toast.fn;
            toast.fn = NULL;
            toast.until = 0;
            fn(toast.user);
            return;
        }
    }
    ui_text(r_inset(r, 16, 0), toast.text, FONT_BODY, ui_alpha(theme.text, a), UI_CENTER);
}

void ui_overlays(void) {
    if (ui_panning()) pan_draw();
    int under = menus_open();
    if (under) message();
    ui.blocked = 0;
    menus_draw();
    if (!tip.asked || tip.id != ui.hot) tip.id = 0;
    tip.asked = 0;
    if (tip.id && !ui.down) {
        float t = (float)(ui.time - tip.since);
        if (t < 0.45f) {
            ui.animating = 1;
        } else {
            float w = ui_text_width(tip.text, FONT_SMALL) + 20, x = tip.anchor.x + (tip.anchor.w - w) / 2;
            float y = tip.anchor.y + tip.anchor.h + 6;
            if (y + 28 > ui.h) y = tip.anchor.y - 34;
            R r = r_make(K_CLAMP(x, 6, K_MAX(ui.w - w - 6, 6)), y, w, 28);
            ui_shadow(r, 7, 10, 0.35f);
            ui_fill(r, theme.active, 7);
            ui_text(r, tip.text, FONT_SMALL, theme.text, UI_CENTER);
        }
    }
    if (!under) message();
    /* Tab with nothing focused, or past the last stop, goes to the first one */
    if (tab_take_next || ui_key(VK_TAB, 0)) {
        ui.focus = tab_first;
        keyboard_nav = 1;
        ui_redraw();
    }
    tab_take_next = 0;
    tab_prev = tab_first = 0;
}

/* ---- scrolling ---- */

int ui_scrollbar(u32 id, R t, float *pos, float page, float total) {
    static float grab;
    int flat = t.w > t.h;
    float from = flat ? t.x : t.y, length = flat ? t.w : t.h, m = flat ? ui.mx : ui.my;
    if (total <= page || length < 40) return 0;
    float size = K_MAX(length * page / total, 36), range = length - size, max = total - page, old = *pos;
    float at = from + range * K_CLAMP(*pos / max, 0, 1);
    int inside = !ui.blocked && r_has(t, ui.mx, ui.my);
    if (inside && !ui.active) {
        ui.hot = id;
        if (ui.pressed) {
            ui.active = id;
            grab = m >= at && m < at + size ? m - at : size / 2;
        }
    }
    if (ui.active == id) {
        ui.hot = id;
        *pos = K_CLAMP((m - grab - from) / range, 0, 1) * max;
        at = from + range * (*pos / max);
    }
    float h = ui_anim(id, inside || ui.active == id ? 1.0f : 0.0f, 16), thick = 5 + 3 * h;
    R thumb = flat ? r_make(at, t.y + (t.h - thick) / 2, size, thick) : r_make(t.x + (t.w - thick) / 2, at, thick, size);
    ui_fill(thumb, ui_mix(theme.active, theme.muted, 0.3f + 0.45f * h), 4);
    return *pos != old;
}

void ui_scroll_begin(u32 id, R r, UiScroll *s) {
    (void)id;
    s->target = K_CLAMP(s->target, 0, K_MAX(s->content - r.h, 0));
    if (s->y != s->target) {
        s->y += (s->target - s->y) * (1 - expf(-ui.dt * 20));
        if (fabsf(s->y - s->target) < 0.4f) s->y = s->target;
        else ui.animating = 1;
    }
    ui_clip_push(r);
}

/* The wheel and the keys are asked for at the end: a list inside another has
 * already had its turn. */
void ui_scroll_end(u32 id, R r, UiScroll *s, float content) {
    ui_clip_pop();
    float max = K_MAX(content - r.h, 0), dx, dy, was = s->target;
    if (s->content != content) {
        s->content = content;
        ui.animating = 1;
    }
    if (max > 0 && !ui.blocked && r_has(r, ui.mx, ui.my) && ui.wheel != 0) {
        s->target -= ui.wheel * 96;
        ui.wheel = 0;
    }
    if (max > 0 && !ui_keys_taken() && r.w > ui.w * 0.5f && r.h > ui.h * 0.5f) { /* the main one */
        s->target += (r.h - 60) * (float)(ui_key(VK_NEXT, 0) - ui_key(VK_PRIOR, 0)) + 60 * (float)(ui_key(VK_DOWN, 0) - ui_key(VK_UP, 0));
        if (ui_key(VK_HOME, 0) || ui_key(VK_HOME, 1)) s->target = 0;
        if (ui_key(VK_END, 0) || ui_key(VK_END, 1)) s->target = max;
    }
    if (ui_pan(id, r, 0, max > 0, &dx, &dy)) s->y = s->target = s->y + dy;
    s->target = K_CLAMP(s->target, 0, max);
    s->y = K_CLAMP(s->y, 0, max);
    if (s->target != was) ui.animating = 1;
    R t = r_make(r.x + r.w - 16, r.y + 4, 16, r.h - 8);
    if (ui_scrollbar(id, t, &s->y, r.h, content)) s->target = s->y;
}
