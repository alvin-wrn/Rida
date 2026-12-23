/*
 * First run. The app is an empty shell until it has a language, a theme and at
 * least one format, so a small window asks for those before anything else.
 */
#include "addons/addons.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "ui/icon.h"
#include "views/views.h"

#include <stdio.h>

static int step, waiting; /* waiting: move on when the installations end */
static char chosen[2][64] = {"en", "dark"};
static char formats[32][64];
static int nformats;
static UiScroll scroll[3];

int setup_needed(void) { return !setting("setup", NULL) || !addons_count_kind(ADDON_FORMAT); }

static int picked(const char *id) {
    for (int i = 0; i < nformats; i++)
        if (!strcmp(formats[i], id)) return i + 1;
    return 0;
}

static void choose(Addon *a) {
    if (a->kind == ADDON_FORMAT) {
        int i = picked(a->id);
        if (i) memmove(formats[i - 1], formats[i], (size_t)(--nformats - (i - 1)) * sizeof(formats[0]));
        else if (nformats < K_COUNT(formats)) k_strlcpy(formats[nformats++], a->id, sizeof(formats[0]));
        return;
    }
    /* languages and themes are applied at once, so the choice can be seen */
    k_strlcpy(chosen[a->kind == ADDON_THEME], a->id, sizeof(chosen[0]));
    if (!addon_use(a->id)) catalog_install(a, 1);
}

static void rows(R r, AddonKind kind, UiScroll *s) {
    float y = r.y - s->y, h = kind == ADDON_LANGUAGE ? 52 : 64, start = y;
    ui_scroll_begin(ui_id("setup.list", kind), r, s);
    for (int i = 0; i < catalog_count(); i++) {
        Addon *a = catalog_at(i);
        float hover;
        if (a->kind != kind) continue;
        R c = r_make(r.x, y, r.w - 14, h - 8);
        y += h;
        int on = kind == ADDON_FORMAT ? picked(a->id) : !strcmp(chosen[kind == ADDON_THEME], a->id);
        if (ui_click(ui_id(a->id, kind), c, &hover) && !waiting) choose(a);
        ui_fill(c, on ? theme.accent_soft : ui_mix(theme.surface, theme.hover, hover), 12);
        R in = r_inset(c, 14, 8), mark = r_right(&in, 26);
        if (a->busy) ui_spinner(mark, theme.accent);
        else if (on) ui_icon(mark, ICON_CHECK, 20, theme.accent);
        if (kind == ADDON_THEME) {
            theme_preview(r_center(r_left(&in, 58), 58, 38), a->preview);
        } else {
            ui_icon(r_left(&in, 30), a->icon ? a->icon : addon_kind_icon(kind), 22, on ? theme.accent : theme.muted);
        }
        r_left(&in, 12);
        if (kind == ADDON_LANGUAGE) {
            ui_text(in, a->name, FONT_STRONG, theme.text, UI_LEFT);
        } else {
            ui_text(r_top(&in, in.h / 2), a->name, FONT_STRONG, theme.text, UI_LEFT);
            ui_text(in, addon_description(a), FONT_SMALL, theme.muted, UI_LEFT);
        }
    }
    ui_scroll_end(ui_id("setup.list", kind), r, s, y - start);
}

static int installed_all(void) {
    if (step < 2) return addons_find(chosen[step]) != NULL;
    for (int i = 0; i < nformats; i++)
        if (!addons_find(formats[i])) return 0;
    return nformats > 0;
}

static void next(void) {
    waiting = 1;
    if (step < 2) {
        Addon *a = catalog_find(chosen[step]);
        if (!addon_use(chosen[step]) && a) catalog_install(a, 1);
        return;
    }
    for (int i = 0; i < nformats; i++) {
        Addon *a = catalog_find(formats[i]);
        if (a && !addons_find(a->id)) catalog_install(a, 0);
    }
}

void setup_draw(R r) {
    static const AddonKind kinds[3] = {ADDON_LANGUAGE, ADDON_THEME, ADDON_FORMAT};
    if (catalog_state() == CATALOG_IDLE) catalog_refresh();
    r = r_inset(r, 34, 0);
    R bottom = r_inset(r_bottom(&r, 76), 0, 18);
    r_top(&r, 6);

    char s[64], a[16];
    snprintf(a, sizeof(a), "%d", step + 1);
    ui_text(r_top(&r, 22), step ? tr_fill(s, sizeof(s), T(SETUP_STEP), a, "3") : T(SETUP_WELCOME), FONT_BODY, theme.accent, UI_LEFT);
    ui_text(r_top(&r, 36), step == 0 ? T(SETUP_LANGUAGE) : step == 1 ? T(SETUP_THEME) : T(SETUP_FORMATS), FONT_TITLE, theme.text, UI_LEFT);
    ui_text(r_top(&r, 26), step == 0 ? T(SETUP_LANGUAGE_HINT) : step == 1 ? T(SETUP_THEME_HINT) : T(SETUP_FORMATS_HINT), FONT_BODY,
            theme.muted, UI_LEFT);
    r_top(&r, 14);

    int ready = catalog_state() == CATALOG_READY;
    if (catalog_state() == CATALOG_LOADING) {
        R c = r_center(r, r.w, 80);
        ui_spinner(r_top(&c, 40), theme.accent);
        ui_text(c, T(CATALOG_LOADING), FONT_BODY, theme.muted, UI_CENTER);
    } else if (!ready) {
        R c = r_center(r, r.w, 130);
        ui_icon(r_top(&c, 44), ICON_WARNING, 34, theme.muted);
        ui_text(r_top(&c, 34), T(CATALOG_ERROR), FONT_BODY, theme.text, UI_CENTER);
        c = r_center(c, ui_button_width(T(RETRY)), 38);
        if (ui_button(ui_id("setup.retry", 0), c, T(RETRY), BTN_PRIMARY, 1)) catalog_refresh();
    } else {
        rows(r_make(r.x, r.y, r.w + 14, r.h), kinds[step], &scroll[step]); /* the scroll bar goes in the margin */
    }

    /* progress: three dots, the current one longer */
    for (int i = 0; i < 3; i++) {
        float w = ui_anim(ui_id("setup.dot", i), i == step ? 1.0f : 0.0f, 14);
        static float x;
        if (!i) x = bottom.x;
        ui_fill(r_make(x, bottom.y + bottom.h / 2 - 3, 6 + 16 * w, 6), i <= step ? theme.accent : theme.active, 3);
        x += 6 + 16 * w + 6;
    }
    const char *label = step == 2 ? T(SETUP_START) : T(CONTINUE);
    int can = ready && !waiting && (step < 2 || nformats > 0);
    R b = r_right(&bottom, ui_button_width(label) + 14);
    if (waiting) {
        ui_fill(b, theme.active, 9);
        ui_spinner(b, theme.accent);
    } else if (ui_button(ui_id("setup.next", 0), b, label, BTN_PRIMARY, can) || (can && ui_key(VK_RETURN, 0))) {
        next();
    }
    r_right(&bottom, 10);
    if (step && !waiting && ui_button(ui_id("setup.back", 0), r_right(&bottom, ui_button_width(T(BACK))), T(BACK), BTN_QUIET, 1)) step--;

    if (waiting && !catalog_busy()) {
        waiting = 0;
        if (!installed_all()) return; /* a message has said why */
        if (step < 2) step++;
        else app_setup_finished();
        ui_redraw();
    }
}
