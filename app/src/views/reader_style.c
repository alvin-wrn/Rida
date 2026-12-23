/* How to read: sheet, light, arrangement and lettering. Shown beside the page
 * and in Settings. */
#include "core/fonts.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/shelf.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

static float title(R r, float y, const char *text) {
    ui_text(r_make(r.x, y + 8, r.w, 26), text, FONT_STRONG, theme.text, UI_LEFT);
    return y + 40;
}

static float slider(R r, float y, const char *name, const char *label, float *v, float min, float max, const char *value, int *changed) {
    R row = r_make(r.x, y, r.w, 30);
    ui_text(r_left(&row, r.w * 0.36f), label, FONT_BODY, theme.muted, UI_LEFT);
    ui_text(r_right(&row, 46), value, FONT_SMALL, theme.muted, UI_RIGHT);
    *changed |= ui_slider(ui_id(name, 0), row, v, min, max);
    return y + 34;
}

/* ---- colours chosen by hand ---- */

static void to_hsl(u32 c, float *h, float *s, float *l) {
    float r = (float)(c >> 16 & 255) / 255, g = (float)(c >> 8 & 255) / 255, b = (float)(c & 255) / 255;
    float hi = K_MAX(r, K_MAX(g, b)), lo = K_MIN(r, K_MIN(g, b)), d = hi - lo;
    *l = (hi + lo) / 2;
    if (d < 0.001f) {
        *s = 0;
        return; /* grey: keep whatever hue was there */
    }
    *s = d / (1 - fabsf(2 * *l - 1));
    *h = hi == r ? fmodf((g - b) / d + 6, 6) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
    *h /= 6;
}

static u32 from_hsl(float h, float s, float l) {
    float v[3], c = (1 - fabsf(2 * l - 1)) * s, m = l - c / 2;
    for (int i = 0; i < 3; i++) {
        float k = fmodf(h * 6 + (float)((3 - i) % 3) * 2, 6); /* red, green, blue */
        v[i] = m + c * K_CLAMP(fabsf(k - 3) - 1, 0, 1);
    }
    return 0xFF000000u | (u32)(v[0] * 255 + 0.5f) << 16 | (u32)(v[1] * 255 + 0.5f) << 8 | (u32)(v[2] * 255 + 0.5f);
}

static float custom_colors(R r, float y, int *changed) {
    static int which, loaded = -1;
    static float h, s, l;
    static u32 made;
    const char *names[2] = {T(PAPER), T(INK)};
    if (ui_segments(ui_id("style.which", 0), r_make(r.x, y, r.w, 34), names, 2, &which)) loaded = -1;
    u32 *c = which ? &style.ink : &style.paper;
    if (loaded != which || made != *c) to_hsl(*c, &h, &s, &l), loaded = which, made = *c;
    y += 42;
    int moved = 0;
    y = slider(r, y, "style.h", T(HUE), &h, 0, 0.999f, "", &moved);
    y = slider(r, y, "style.s", T(SATURATION), &s, 0, 1, "", &moved);
    y = slider(r, y, "style.l", T(LIGHTNESS), &l, 0, 1, "", &moved);
    if (moved) *c = made = from_hsl(h, s, l), *changed = 1;
    return y + 4;
}

/* ---- fonts ---- */

static float font_picker(R r, float y, int *changed) {
    static int open;
    static char filter[60];
    static UiScroll scroll;
    float h;
    R box = r_make(r.x, y, r.w, 36);
    if (ui_click(ui_id("style.font", 0), box, &h)) open = !open;
    ui_fill(box, ui_mix(theme.hover, theme.active, h), 9);
    R in = r_inset(box, 12, 0);
    ui_icon(r_right(&in, 20), open ? ICON_UP : ICON_DOWN, 16, theme.muted);
    ui_text(in, style.font[0] ? style.font : T(FONT_BOOK), FONT_BODY, theme.text, UI_LEFT);
    y += 42;
    if (!open) return y;
    const FontFamily *f;
    int n = fonts_list(&f);
    ui_text_field(ui_id("style.filter", 0), r_make(r.x, y, r.w, 34), filter, sizeof(filter), T(FONT_SEARCH), ICON_SEARCH);
    y += 40;
    R list = r_make(r.x, y, r.w, 230);
    ui_fill(list, theme.window, 9);
    if (!n) {
        ui_spinner(list, theme.accent);
        return y + 240;
    }
    static int *shown, cap;
    int count = 0;
    if (!filter[0]) K_PUSH(shown, count, cap, -1);
    for (int i = 0; i < n; i++)
        if (!filter[0] || text_contains(f[i].name, filter)) K_PUSH(shown, count, cap, i);
    ui_scroll_begin(ui_id("style.fonts", 0), list, &scroll);
    for (int i = K_MAX((int)(scroll.y / 30), 0); i < count; i++) {
        R row = r_make(list.x + 4, list.y + 4 + (float)i * 30 - scroll.y, list.w - 18, 28);
        if (row.y > list.y + list.h) break;
        const char *name = shown[i] < 0 ? "" : f[shown[i]].name;
        int on = !strcmp(name, style.font);
        if (ui_click(ui_id("style.font.item", i), row, &h)) {
            k_strlcpy(style.font, name, sizeof(style.font));
            *changed = 1;
        }
        ui_fill(row, on ? theme.accent_soft : ui_alpha(theme.hover, h), 7);
        R t = r_inset(row, 10, 0);
        if (shown[i] >= 0 && f[shown[i]].added) ui_icon(r_right(&t, 18), ICON_PLUS, 13, theme.accent);
        ui_text(t, *name ? name : T(FONT_BOOK), FONT_BODY, on ? theme.accent : theme.text, UI_LEFT);
    }
    ui_scroll_end(ui_id("style.fonts", 0), list, &scroll, (float)count * 30 + 8);
    y += 238;
    if (ui_button(ui_id("style.install", 0), r_make(r.x, y, ui_button_width(T(FONT_INSTALL)), 34), T(FONT_INSTALL), BTN_NORMAL, 1)) app_browse(BROWSE_FONT);
    return y + 42;
}

static float lettering(R r, float y) {
    int changed = 0;
    char s[24];
    y = title(r, y, T(LETTERING));
    y = font_picker(r, y, &changed);
    float size = (float)setting_num("font_scale", 1);
    int resized = 0;
    snprintf(s, sizeof(s), "%d%%", (int)(size * 100 + 0.5f));
    y = slider(r, y, "style.size", T(TEXT_SIZE), &size, 0.6f, 2.5f, s, &resized);
    if (resized) {
        size = roundf(size * 20) / 20;
        setting_set_num("font_scale", (double)size);
        rd.font_scale = size;
        changed = 1;
    }
    /* the far left of each slider is "as the book says" */
    float line = style.line_height > 0 ? style.line_height : 0.9f;
    if (style.line_height > 0) snprintf(s, sizeof(s), "%.1f", (double)line);
    y = slider(r, y, "style.line", T(LINE_HEIGHT), &line, 0.9f, 2.6f, style.line_height > 0 ? s : T(AS_BOOK), &changed);
    style.line_height = line < 0.98f ? 0 : line;
    float margin = style.margin;
    snprintf(s, sizeof(s), "%d", (int)margin);
    y = slider(r, y, "style.margin", T(MARGINS), &margin, 0, 240, margin >= 1 ? s : T(AS_BOOK), &changed);
    style.margin = margin < 4 ? 0 : roundf(margin);
    float letter = style.letter, word = style.word;
    snprintf(s, sizeof(s), "%d%%", (int)(letter * 100 + 0.5f));
    y = slider(r, y, "style.letter", T(LETTER_SPACING), &letter, 0, 0.3f, letter > 0.004f ? s : T(AS_BOOK), &changed);
    style.letter = letter < 0.005f ? 0 : letter;
    snprintf(s, sizeof(s), "%d%%", (int)(word * 100 + 0.5f));
    y = slider(r, y, "style.word", T(WORD_SPACING), &word, 0, 0.8f, word > 0.004f ? s : T(AS_BOOK), &changed);
    style.word = word < 0.005f ? 0 : word;
    const char *align[3] = {T(AS_BOOK), T(ALIGN_LEFT), T(ALIGN_JUSTIFY)};
    changed |= ui_segments(ui_id("style.align", 0), r_make(r.x, y + 4, r.w, 34), align, 3, &style.align);
    y += 48;
    if (changed) reader_style_changed(1);
    return y;
}

/* ---- all of it ---- */

float style_controls(R r, float y, int letters) {
    const char *names[SHEETS] = {T(SHEET_ORIGINAL), T(SHEET_WHITE_NAME), T(SHEET_SEPIA_NAME), T(SHEET_GREY_NAME), T(SHEET_NIGHT_NAME), T(SHEET_SUN_NAME), T(SHEET_CUSTOM_NAME)};
    int changed = 0, light = 0;
    char s[24];
    y = title(r, y, T(SHEET));
    float gap = 8, w = floorf((r.w - gap * 3) / 4);
    for (int i = 0; i < SHEETS; i++) {
        u32 paper, ink, link;
        float h;
        R c = r_make(r.x + (float)(i % 4) * (w + gap), y + (float)(i / 4) * 74, w, 50);
        style_colors(i, letters, &paper, &ink, &link);
        if (ui_click(ui_id("style.sheet", i), c, &h)) style.sheet = i, changed = 1;
        if (i == style.sheet) ui_fill(r_inset(c, -3, -3), theme.accent, 12);
        else if (h > 0) ui_fill(r_inset(c, -2 * h, -2 * h), theme.active, 11);
        ui_fill(c, paper, 9);
        ui_text(c, "Aa", FONT_HEADING, ink, UI_CENTER);
        ui_text(r_make(c.x - 4, c.y + 52, w + 8, 18), names[i], FONT_SMALL, i == style.sheet ? theme.accent : theme.muted, UI_CENTER);
    }
    y += (float)((SHEETS + 3) / 4) * 74 + 6;
    if (style.sheet == SHEET_CUSTOM) y = custom_colors(r, y, &changed);
    snprintf(s, sizeof(s), "%d%%", (int)(style.contrast * 100 + 0.5f));
    y = slider(r, y, "style.contrast", T(CONTRAST), &style.contrast, 0, 1, s, &changed);

    y = title(r, y, T(LIGHT));
    float bright = 1 - style.dim;
    snprintf(s, sizeof(s), "%d%%", (int)(bright * 100 + 0.5f));
    y = slider(r, y, "style.dim", T(BRIGHTNESS), &bright, 0, 1, s, &light);
    style.dim = 1 - bright;
    snprintf(s, sizeof(s), "%d%%", (int)(style.warmth * 100 + 0.5f));
    y = slider(r, y, "style.warm", T(WARMTH), &style.warmth, 0, 1, s, &light);
    if (light) style_save();
    if (changed) reader_style_changed(1);

    changed = 0;
    y = title(r, y, T(ARRANGEMENT));
    const char *move[2] = {T(MOVE_SCROLL), T(MOVE_PAGES)};
    changed |= ui_segments(ui_id("style.move", 0), r_make(r.x, y, r.w, 34), move, 2, &style.paged);
    y += 42;
    const char *spread[3] = {T(SPREAD_SINGLE), T(SPREAD_DOUBLE), T(SPREAD_BOOK)};
    changed |= ui_segments(ui_id("style.spread", 0), r_make(r.x, y, r.w, 34), spread, 3, &style.spread);
    y += 48;
    if (changed) {
        if (!rd.reflow) rd.fit = style.paged || style.spread ? FIT_PAGE : FIT_WIDTH;
        reader_style_changed(1);
        reader_fit();
    }
    if (letters) y = lettering(r, y);
    return y;
}

void reader_style_draw(R r) {
    ui_ground(r, theme.surface);
    R head = r_inset(r_top(&r, 52), 18, 8);
    if (ui_icon_button(ui_id("style.close", 0), r_right(&head, 36), ICON_CLOSE, T(CLOSE), 0)) rd.style_open = 0;
    ui_text(head, T(READING_STYLE), FONT_HEADING, theme.text, UI_LEFT);
    u32 id = ui_id("style.scroll", 0);
    ui_scroll_begin(id, r, &rd.style_scroll);
    float y = r.y - rd.style_scroll.y, start = y;
    y = style_controls(r_make(r.x + 18, r.y, r.w - 42, r.h), y, rd.reflow);
    ui_scroll_end(id, r, &rd.style_scroll, y - start + 40);
}
