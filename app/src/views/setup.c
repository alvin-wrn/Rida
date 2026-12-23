/*
 * First run. The app is an empty shell until it has a language, a theme and at
 * least one format, so a small window asks where to keep them and which ones
 * before anything else. It
 * comes back if one of them goes missing or cannot be read.
 */
#include "addons/place.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "ui/icon.h"
#include "views/settings_parts.h"
#include "views/views.h"

#include <stdio.h>

enum { PLACE, LANGUAGE, THEME, FORMATS, STEPS };
static int step = -1, waiting; /* waiting: move on when the installations end */
static char chosen[2][64];
static char formats[32][64];
static int nformats;
static char tried[32][64]; /* installed only to see how they look */
static int ntried;
static UiScroll scroll[STEPS];

static int lacks(int s) {
    if (s == PLACE) return place_missing();
    return s == FORMATS ? !addons_count_kind(ADDON_FORMAT) : !addon_chosen(s == LANGUAGE ? ADDON_LANGUAGE : ADDON_THEME);
}

int setup_needed(void) { return !setting("setup", NULL) || lacks(LANGUAGE) || lacks(THEME) || lacks(FORMATS); }

/* The first time every step is shown; later, only what has gone missing. */
static int next_step(int s) {
    int all = !setting("setup", NULL);
    while (s < STEPS && !all && !lacks(s)) s++;
    return s;
}

static int picked(const char *id) {
    for (int i = 0; i < nformats; i++)
        if (!strcmp(formats[i], id)) return i + 1;
    return 0;
}

/* languages and themes are applied at once, so the choice can be seen */
static void apply(Addon *a) {
    k_strlcpy(chosen[a->kind == ADDON_THEME], a->id, sizeof(chosen[0]));
    if (addon_use(a->id)) return;
    if (ntried < K_COUNT(tried)) k_strlcpy(tried[ntried++], a->id, sizeof(tried[0]));
    catalog_install(a, 1);
}

static void choose(Addon *a) {
    if (a->kind == ADDON_FORMAT) {
        int i = picked(a->id);
        if (i) memmove(formats[i - 1], formats[i], (size_t)(--nformats - (i - 1)) * sizeof(formats[0]));
        else if (nformats < K_COUNT(formats)) k_strlcpy(formats[nformats++], a->id, sizeof(formats[0]));
    } else {
        apply(a);
    }
}

/* Only what was chosen stays: the rest would be taking up space for nothing. */
static void forget_tried(void) {
    for (int i = 0; i < ntried; i++)
        if (strcmp(tried[i], chosen[0]) && strcmp(tried[i], chosen[1])) addon_remove(tried[i]);
    ntried = 0;
}

/* Starts with the language of Windows, if there is one like it. */
static void suggest(void) {
    Addon *best = step == LANGUAGE ? catalog_own_language() : catalog_find("dark");
    for (int i = 0; i < catalog_count() && !best; i++)
        if (catalog_at(i)->kind == ADDON_THEME) best = catalog_at(i);
    if (best) apply(best);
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
    if (step == PLACE) return 1;
    if (step < FORMATS) return addon_chosen(step == LANGUAGE ? ADDON_LANGUAGE : ADDON_THEME);
    for (int i = 0; i < nformats; i++)
        if (!addons_find(formats[i])) return 0;
    return nformats > 0;
}

static void next(void) {
    waiting = 1;
    if (step == PLACE) return;
    if (step < FORMATS) {
        const char *id = chosen[step == THEME];
        Addon *a = catalog_find(id);
        if (!addon_use(id) && a) catalog_install(a, 1);
        return;
    }
    for (int i = 0; i < nformats; i++) {
        Addon *a = catalog_find(formats[i]);
        if (a && !addons_find(a->id)) catalog_install(a, 0);
    }
}

static int round_button(const char *name, R r, const char *icon) {
    float h;
    int click = ui_click(ui_id(name, 0), r, &h);
    ui_fill(r, ui_mix(theme.accent, theme.accent_hover, h), 9);
    ui_icon(r, icon, 20, theme.on_accent);
    return click;
}

/* Until there is a language there is nothing to say it with, so the first
 * screen makes do with pictures and the names of the languages. */
void setup_draw(R r) {
    static const AddonKind kinds[STEPS] = {ADDON_KINDS, ADDON_LANGUAGE, ADDON_THEME, ADDON_FORMAT};
    int words = i18n_language()[0] != 0, first = !setting("setup", NULL);
    if (step < 0) step = next_step(PLACE);
    if (catalog_state() == CATALOG_IDLE) catalog_refresh();
    int ready = catalog_state() == CATALOG_READY;
    if (ready && !words) catalog_borrow_language();
    if (ready && (step == LANGUAGE || step == THEME) && !chosen[step == THEME][0]) suggest();
    r = r_inset(r, 34, 0);
    R bottom = r_inset(r_bottom(&r, 76), 0, 18);
    r_top(&r, 6);

    R head = r_top(&r, 84);
    if (words) {
        char s[64], a[16];
        snprintf(a, sizeof(a), "%d", step + 1);
        ui_text(r_top(&head, 22), !first ? T(SETUP_AGAIN) : step ? tr_fill(s, sizeof(s), T(SETUP_STEP), a, "4") : T(SETUP_WELCOME), FONT_BODY, theme.accent, UI_LEFT);
        ui_text(r_top(&head, 36), step == PLACE ? T(SETUP_PLACE) : step == LANGUAGE ? T(SETUP_LANGUAGE) : step == THEME ? T(SETUP_THEME) : T(SETUP_FORMATS), FONT_TITLE, theme.text, UI_LEFT);
        ui_text(head, step == PLACE ? T(SETUP_PLACE_HINT) : step == LANGUAGE ? T(SETUP_LANGUAGE_HINT) : step == THEME ? T(SETUP_THEME_HINT) : T(SETUP_FORMATS_HINT), FONT_BODY, theme.muted, UI_LEFT);
    } else {
        ui_icon(r_left(&head, 48), step == PLACE ? ICON_FOLDER : addon_kind_icon(kinds[step]), 42, theme.accent);
    }
    r_top(&r, 14);

    if (catalog_state() == CATALOG_LOADING) {
        R c = r_center(r, r.w, 80);
        ui_spinner(r_top(&c, 40), theme.accent);
        if (words) ui_text(c, T(CATALOG_LOADING), FONT_BODY, theme.muted, UI_CENTER);
    } else if (!ready) {
        R c = r_center(r, r.w, 130);
        ui_icon(r_top(&c, 44), ICON_WARNING, 34, theme.muted);
        R text = r_top(&c, 34);
        if (words) ui_text(text, T(CATALOG_ERROR), FONT_BODY, theme.text, UI_CENTER);
        if (round_button("setup.retry", r_center(c, 58, 38), ICON_REFRESH)) catalog_refresh();
    } else if (step == PLACE) {
        if (words) {
            float y = settings_place(r, r.y);
            ui_text_wrap(r_make(r.x, y + 6, r.w, 0), T(PLACE_HINT), FONT_BODY, theme.muted, 0);
        } else {
            ui_spinner(r_top(&r, 60), theme.accent); /* the words are on their way */
        }
    } else {
        rows(r_make(r.x, r.y, r.w + 14, r.h), kinds[step], &scroll[step]); /* the scroll bar goes in the margin */
    }

    /* progress: three dots, the current one longer */
    float x = bottom.x;
    for (int i = 0; i < STEPS && first; i++) {
        float w = ui_anim(ui_id("setup.dot", i), i == step ? 1.0f : 0.0f, 14);
        ui_fill(r_make(x, bottom.y + bottom.h / 2 - 3, 6 + 16 * w, 6), i <= step ? theme.accent : theme.active, 3);
        x += 6 + 16 * w + 6;
    }
    int can = ready && !waiting && !place_changing() && (step == PLACE || (step == FORMATS ? nformats > 0 : chosen[step == THEME][0] != 0)), go = 0;
    const char *label = !words ? "" : step == FORMATS ? T(SETUP_START) : T(CONTINUE);
    R b = r_right(&bottom, words ? ui_button_width(label) + 14 : 64);
    if (waiting) {
        ui_fill(b, theme.active, 9);
        ui_spinner(b, theme.accent);
    } else {
        go = words ? ui_button(ui_id("setup.next", 0), b, label, BTN_PRIMARY, can) : can && round_button("setup.next", b, ICON_FORWARD);
        go |= can && ui_key(VK_RETURN, 0);
    }
    if (go) next();
    r_right(&bottom, 10);
    if (first && step && !waiting && !catalog_busy() && ui_button(ui_id("setup.back", 0), r_right(&bottom, ui_button_width(T(BACK))), T(BACK), BTN_QUIET, 1)) step--;

    if (waiting && !catalog_busy() && !place_changing()) {
        waiting = 0;
        if (!installed_all()) return; /* a message has said why */
        step = next_step(step + 1);
        if (step == STEPS) {
            forget_tried();
            step = -1;
            app_setup_finished();
        }
        ui_redraw();
    }
}