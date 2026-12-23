/* Which file this is: its kind and where it lives, over the top of the page. */
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/paths.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/reader_state.h"

/* The last parts of the path that fit in `width`: "... > Manuals > a.pdf". */
static void parts(R r, char *path, float width) {
    static const float arrow = 18;
    char *p[64];
    int n = 0, first;
    for (char *s = strtok(path, "\\"); s && n < K_COUNT(p); s = strtok(NULL, "\\")) p[n++] = s;
    float w = 0;
    for (first = n; first > 0; first--) {
        float one = ui_text_width(p[first - 1], FONT_SMALL) + 2 + (first < n ? arrow : 0);
        if (w + one > width && first < n) break;
        w += one;
    }
    for (int i = first; i < n; i++) {
        int last = i == n - 1;
        ui_text(r_left(&r, K_MIN(ui_text_width(p[i], FONT_SMALL) + 2, r.w)), p[i], FONT_SMALL, last ? theme.text : theme.muted, UI_LEFT);
        if (!last) ui_icon(r_left(&r, arrow), ICON_FORWARD, 11, theme.muted);
    }
}

static float measure(const char *path, float width) {
    float w = 0;
    size_t end = strlen(path);
    for (int k = 0; end; k++) {
        size_t a = end;
        while (a && path[a - 1] != '\\') a--;
        float one = ui_text_width_n(path + a, end - a, FONT_SMALL) + 2 + (k ? 18.0f : 0);
        if (w + one > width && k) break;
        w += one;
        end = a ? a - 1 : 0;
    }
    return K_MIN(w, width);
}

void reader_chip_draw(R r, float show) {
    char kind[64], ext[16];
    const R none = {0, 0, 0, 0};
    reader_overlay_set(2, none);
    if (!rd.doc || show <= 0.01f) return;
    path_extension(rd.doc->path, ext, sizeof(ext));
    format_label(ext, kind, sizeof(kind));
    if (!kind[0]) k_strlcpy(kind, ext, sizeof(kind));
    char *path = k_wide_to_utf8(rd.doc->path);
    float label = ui_text_width(kind, FONT_SMALL) + 16, room = K_MIN(r.w - 40 - (rd.find_open ? 470 : 0), 480) - label - 22;
    if (room > 90) {
        float w = measure(path, room), h;
        R b = r_make(r.x + 16, r.y + 12 - (1 - show) * 60, label + w + 22, 34), in = r_inset(b, 6, 6);
        reader_overlay_set(2, b);
        ui_shadow(b, 10, 16, 0.35f);
        int click = ui_click(ui_id("chip", 0), b, &h);
        ui_fill(b, ui_mix(theme.raised, theme.hover, h), 10);
        if (ui.hot == ui_id("chip", 0)) ui_tooltip(b, path);
        R badge = r_left(&in, label);
        ui_fill(badge, theme.accent_soft, 6);
        ui_text(badge, kind, FONT_SMALL, theme.accent, UI_CENTER);
        r_left(&in, 8);
        char *copy = k_strdup(path);
        parts(in, copy, w);
        k_free(copy);
        if (click) show_in_folder(rd.doc->path);
    }
    k_free(path);
}