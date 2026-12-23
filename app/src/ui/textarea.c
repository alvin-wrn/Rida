/* Editor of several lines. Only the one with the keyboard keeps any state. */
#include "core/i18n.h"
#include "platform/shell.h"
#include "platform/window.h"
#include "ui/parts.h"

#include <math.h>

#define PAD 10.0f
#define STEPS 64

typedef struct Line { int from, len; } Line;
typedef struct Snap { char *text; int caret, anchor; } Snap;
typedef struct Stack { Snap v[STEPS]; int n; } Stack;
typedef enum { NONE, TYPING, ERASING, OTHER } Kind;

u32 ui_area;

static struct {
    int caret, anchor;
    float scroll, column; /* column: x to go back to when moving up and down, -1 = none */
    int follow;           /* bring the caret into view */
    Stack undo, redo;
    Kind last;
    double at;
} area;

/* ---- lines, worked out again only when something changed ---- */

static struct { u64 key; Line *v; int n, cap; } layouts[4];
static int turn;

static int layout(const char *s, float w, const Line **out) {
    u64 key = k_hash(s, strlen(s), (u64)(w * 16) + 1) | 1;
    for (int i = 0; i < K_COUNT(layouts); i++)
        if (layouts[i].key == key) return *out = layouts[i].v, layouts[i].n;
    int k = turn++ % K_COUNT(layouts);
    const char *p = s, *rest;
    layouts[k].key = key;
    layouts[k].n = 0;
    do {
        Line l = {(int)(p - s), (int)ui_text_break(p, FONT_BODY, w, &rest)};
        K_PUSH(layouts[k].v, layouts[k].n, layouts[k].cap, l);
        p = rest;
    } while (*p);
    if (p > s && p[-1] == '\n') { /* the empty line after the last break */
        Line l = {(int)(p - s), 0};
        K_PUSH(layouts[k].v, layouts[k].n, layouts[k].cap, l);
    }
    *out = layouts[k].v;
    return layouts[k].n;
}

static int line_of(const Line *l, int n, int at) {
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (l[mid].from <= at) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

static int at_x(const char *s, Line l, float x) {
    const char *p = s + l.from, *end = p + l.len;
    float before = 0;
    while (p < end) {
        const char *q = p;
        k_utf8_next(&q, end);
        float w = ui_text_width_n(s + l.from, (size_t)(q - s - l.from), FONT_BODY);
        if (x < (before + w) / 2) break;
        before = w;
        p = q;
    }
    return (int)(p - s);
}

static float x_of(const char *s, Line l, int at) { return ui_text_width_n(s + l.from, (size_t)K_CLAMP(at - l.from, 0, l.len), FONT_BODY); }

/* ---- undo ---- */

static void push(Stack *k, const char *s) {
    if (k->n == STEPS) {
        k_free(k->v[0].text);
        memmove(k->v, k->v + 1, sizeof(Snap) * (STEPS - 1));
        k->n--;
    }
    Snap x = {k_strdup(s), area.caret, area.anchor};
    k->v[k->n++] = x;
}

static void clear(Stack *k) {
    while (k->n) k_free(k->v[--k->n].text);
}

static void record(const char *s, Kind kind) {
    if (kind == OTHER || kind != area.last || ui.time - area.at > 1) push(&area.undo, s);
    clear(&area.redo);
    area.last = kind;
    area.at = ui.time;
}

static int step_back(Stack *from, Stack *to, char *buf, int size) {
    if (!from->n) return 0;
    push(to, buf);
    Snap x = from->v[--from->n];
    k_strlcpy(buf, x.text, (size_t)size);
    area.caret = x.caret;
    area.anchor = x.anchor;
    k_free(x.text);
    area.last = NONE;
    return 1;
}

/* ---- editing ---- */

static int before(const char *s, int i) {
    if (i > 0) i--;
    while (i > 0 && ((u8)s[i] & 0xC0) == 0x80) i--;
    return i;
}
static int after(const char *s, int i) {
    if (s[i]) i++;
    while (((u8)s[i] & 0xC0) == 0x80) i++;
    return i;
}
static int space(char c) { return c == ' ' || c == '\n'; }
int word_before(const char *s, int i) {
    while (i > 0 && space(s[i - 1])) i--;
    while (i > 0 && !space(s[i - 1])) i--;
    return i;
}
int word_after(const char *s, int i) {
    while (s[i] && !space(s[i])) i++;
    while (space(s[i])) i++;
    return i;
}

static void replace(char *buf, int size, const char *with) {
    int a = K_MIN(area.caret, area.anchor), b = K_MAX(area.caret, area.anchor), len = (int)strlen(buf), n = (int)strlen(with);
    int room = size - 1 - (len - (b - a));
    if (n > room) {
        n = room;
        while (n > 0 && ((u8)with[n] & 0xC0) == 0x80) n--;
        ui_toast(T(TEXT_FULL));
    }
    memmove(buf + a + n, buf + b, (size_t)(len - b + 1));
    memcpy(buf + a, with, (size_t)n);
    area.caret = area.anchor = a + n;
}

static void copy(const char *s) {
    int a = K_MIN(area.caret, area.anchor), b = K_MAX(area.caret, area.anchor);
    if (a == b) return;
    char *t = k_strndup(s + a, (size_t)(b - a));
    clipboard_set(t);
    k_free(t);
}

static int keys(char *buf, int size, float w, int page) {
    const Line *l;
    int changed = 0, n = layout(buf, w, &l), len = (int)strlen(buf);
    for (int m = 0; m < 4; m++) { /* Ctrl moves by words, Shift selects */
        int to = -1, here = line_of(l, n, area.caret), up = 0;
        int sel = m & 2;
        if (ui_key(VK_LEFT, m)) to = m & 1 ? word_before(buf, area.caret) : area.caret != area.anchor && !sel ? K_MIN(area.caret, area.anchor) : before(buf, area.caret);
        else if (ui_key(VK_RIGHT, m)) to = m & 1 ? word_after(buf, area.caret) : area.caret != area.anchor && !sel ? K_MAX(area.caret, area.anchor) : after(buf, area.caret);
        else if (ui_key(VK_HOME, m)) to = m & 1 ? 0 : l[here].from;
        else if (ui_key(VK_END, m)) to = m & 1 ? len : l[here].from + l[here].len;
        else if (ui_key(VK_UP, m)) up = -1;
        else if (ui_key(VK_DOWN, m)) up = 1;
        else if (ui_key(VK_PRIOR, m)) up = -page;
        else if (ui_key(VK_NEXT, m)) up = page;
        if (up) {
            if (area.column < 0) area.column = x_of(buf, l[here], area.caret);
            int there = K_CLAMP(here + up, 0, n - 1);
            to = here + up < 0 ? 0 : here + up >= n ? len : at_x(buf, l[there], area.column);
        }
        if (to < 0) continue;
        if (!up) area.column = -1;
        area.caret = to;
        if (!sel) area.anchor = to;
        area.follow = 1;
        area.last = NONE;
    }
    if (ui_key('A', 1)) area.anchor = 0, area.caret = len;
    if (ui_key('C', 1) || ui_key(VK_INSERT, 1)) copy(buf);
    int cut = ui_key('X', 1);
    if (cut && area.caret != area.anchor) {
        copy(buf);
        record(buf, OTHER);
        replace(buf, size, "");
        changed = 1;
    }
    for (int m = 0; m < 2; m++) {
        int back = ui_key(VK_BACK, m), del = !back && ui_key(VK_DELETE, m);
        if (!back && !del) continue;
        int other = area.caret;
        if (area.caret == area.anchor) other = back ? (m ? word_before : before)(buf, area.caret) : (m ? word_after : after)(buf, area.caret);
        else other = area.anchor;
        if (other == area.caret) continue;
        record(buf, ERASING);
        area.anchor = other;
        replace(buf, size, "");
        changed = 1;
    }
    if (ui_key('V', 1) || ui_key(VK_INSERT, 2)) {
        char *t = clipboard_get(), *o = t;
        for (const char *p = t; *p; p++)
            if ((u8)*p >= 32 || *p == '\n') *o++ = *p;
            else if (*p == '\t') *o++ = ' ';
        *o = 0;
        if (*t) {
            record(buf, OTHER);
            replace(buf, size, t);
            changed = 1;
        }
        k_free(t);
    }
    if (ui_key('Z', 1)) changed |= step_back(&area.undo, &area.redo, buf, size), area.follow = 1;
    if (ui_key('Y', 1) || ui_key('Z', 3)) changed |= step_back(&area.redo, &area.undo, buf, size), area.follow = 1;
    ui_key(VK_RETURN, 0); /* it comes as a character too */
    for (int i = 0; i < ui.nchars && !ui.blocked; i++) {
        char t[5] = {0};
        u32 c = ui.chars[i] == '\r' ? '\n' : ui.chars[i];
        if ((c < 32 && c != '\n') || (c == '\n' && ui.chars[i] != '\r') || c == 127) continue;
        k_utf8_put(t, c);
        record(buf, area.caret != area.anchor || space(t[0]) ? OTHER : TYPING);
        replace(buf, size, t);
        changed = 1;
    }
    if (!ui.blocked) ui.nchars = 0;
    if (changed) area.follow = 1, area.column = -1;
    return changed;
}

/* ---- the widget ---- */

float ui_text_area_height(float w, const char *text) {
    const Line *l;
    return (float)layout(text, w - 2 * PAD - 8, &l) * ui_line_height(FONT_BODY) + 2 * PAD;
}

int ui_text_area(u32 id, R r, char *buf, int size, const char *hint) {
    float h, lh = ui_line_height(FONT_BODY);
    int changed = 0;
    ui_tab_stop(id);
    R bar = r_make(r.x + r.w - 14, r.y + 4, 14, r.h - 8);
    R press = r;
    if (ui_text_area_height(r.w, buf) > r.h + 0.5f) press.w -= 14; /* the scroll bar has its own */
    ui_click(id, press, &h);
    int focus = ui.focus == id;
    R in = r_inset(r, PAD, PAD);
    in.w -= 8; /* the scroll bar */
    ui_fill(r, focus ? theme.active : ui_mix(theme.hover, theme.active, h * 0.5f), 9);
    if (ui.hot == id) ui.cursor = UI_CURSOR_TEXT;
    if (focus && ui_area != id) {
        clear(&area.undo);
        clear(&area.redo);
        area.last = NONE;
        area.caret = area.anchor = (int)strlen(buf);
        area.scroll = 0;
        area.column = -1;
        area.follow = 1;
        ui_area = id;
    }
    if (ui.right_pressed && ui.hot == id) ui.focus = id, edit_menu(ui_area == id && area.caret != area.anchor);
    int mine = ui_area == id;
    if (focus) {
        int len = (int)strlen(buf);
        area.caret = K_MIN(area.caret, len);
        area.anchor = K_MIN(area.anchor, len);
        changed = keys(buf, size, in.w, K_MAX((int)(in.h / lh) - 1, 1));
    }
    const Line *l;
    int n = layout(buf, in.w, &l);
    float content = (float)n * lh, scroll = mine ? area.scroll : 0, max = K_MAX(content - in.h, 0);
    if (mine && !ui.blocked && r_has(r, ui.mx, ui.my) && ui.wheel != 0 && max > 0) {
        scroll -= ui.wheel * 3 * lh;
        ui.wheel = 0;
    }
    if (focus && ui.active == id && ui.down && ui.mx >= 0) {
        int line = K_CLAMP((int)floorf((ui.my - in.y + scroll) / lh), 0, n - 1), at = at_x(buf, l[line], ui.mx - in.x);
        area.caret = at;
        if (ui.pressed && !ui.shift) area.anchor = at;
        if (ui.pressed && ui.clicks == 2) {
            area.anchor = at > 0 && space(buf[at - 1]) ? at : word_before(buf, at);
            while (buf[area.caret] && !space(buf[area.caret])) area.caret = after(buf, area.caret);
        } else if (ui.pressed && ui.clicks > 2) {
            area.anchor = l[line].from, area.caret = l[line].from + l[line].len;
        }
        area.column = -1;
        area.last = NONE;
        if (!ui.pressed && ui.clicks == 1) area.follow = 1; /* dragging past the edge scrolls */
        else if (!ui.pressed) ui.active = 0; /* a word or a line stays chosen */
    }
    int here = focus ? line_of(l, n, area.caret) : 0;
    if (focus && area.follow) {
        float y = (float)here * lh;
        if (y < scroll) scroll = y;
        if (y + lh > scroll + in.h) scroll = y + lh - in.h;
        area.follow = 0;
    }
    scroll = K_CLAMP(scroll, 0, max);

    ui_clip_push(r_make(in.x - 2, in.y, in.w + 4, in.h));
    int first = K_MAX((int)(scroll / lh), 0), last = K_MIN(first + (int)(in.h / lh) + 2, n);
    int a = K_MIN(area.caret, area.anchor), b = K_MAX(area.caret, area.anchor);
    for (int i = first; i < last; i++) {
        R line = r_make(in.x, in.y + (float)i * lh - scroll, in.w, lh);
        int end = l[i].from + l[i].len;
        if (focus && a < b && a <= end && b >= l[i].from) {
            float x0 = x_of(buf, l[i], a), x1 = b > end ? x_of(buf, l[i], end) + 5 : x_of(buf, l[i], b);
            if (x1 > x0) ui_fill(r_make(line.x + x0, line.y, x1 - x0, lh), theme.selection, 3);
        }
        ui_text_n(line, buf + l[i].from, (size_t)l[i].len, FONT_BODY, theme.text);
    }
    if (!*buf) ui_text(r_make(in.x, in.y, in.w, lh), hint, FONT_BODY, theme.muted, UI_LEFT);
    if (focus) {
        float x = x_of(buf, l[here], area.caret);
        if (fmod(ui.time, 1.06) < 0.53) ui_fill(r_make(in.x + x, in.y + (float)here * lh - scroll + 1, 1.5f, lh - 2), theme.accent, 0);
        ui.animating = 1; /* the caret blinks */
    }
    ui_clip_pop();
    ui_scrollbar(id + 1, bar, &scroll, in.h, content);
    if (mine) area.scroll = scroll;
    return changed;
}
