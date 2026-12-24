#include "addons/addons.h"
#include "addons/extensions.h"
#include "addons/place.h"
#include "addons/updates.h"
#include "app_links.h"
#include "app_version.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "library/library.h"
#include "library/roots.h"
#include "platform/shell.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/reader.h"
#include "views/reading_style.h"
#include "views/settings_parts.h"
#include "views/views.h"

#include <stdio.h>

typedef enum { TAB_APPEARANCE, TAB_READING, TAB_LANGUAGE, TAB_LIBRARY, TAB_WEB, TAB_AI, TAB_PERFORMANCE, TAB_EXTENSIONS, TAB_ABOUT, TABS } Tab;
static Tab tab;
static UiScroll scroll;

float settings_heading(R r, float y, const char *title, const char *hint) {
    ui_text(r_make(r.x, y, r.w, 34), title, FONT_TITLE, theme.text, UI_LEFT);
    y += 34;
    if (hint) y += ui_text_wrap(r_make(r.x, y + 2, r.w, 0), hint, FONT_BODY, theme.muted, 0) + 2;
    return y + 16;
}

/* Installed languages or themes to choose from, and a way to get more. */
static float choices(R r, float y, AddonKind kind, const char *more) {
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        float h;
        if (a->kind != kind) continue;
        R c = r_make(r.x, y, r.w, 56);
        int on = addon_in_use(a);
        if (ui_click(ui_id(a->id, 9), c, &h)) addon_use(a->id);
        ui_fill(c, on ? theme.accent_soft : ui_mix(theme.surface, theme.raised, h), 12);
        R in = r_inset(c, 14, 8);
        if (on) ui_icon(r_right(&in, 28), ICON_CHECK, 20, theme.accent);
        if (kind == ADDON_THEME) theme_preview(r_center(r_left(&in, 56), 56, 38), a->preview);
        else ui_icon(r_left(&in, 30), ICON_LANGUAGE, 20, on ? theme.accent : theme.muted);
        r_left(&in, 12);
        ui_text(in, a->name, FONT_STRONG, theme.text, UI_LEFT);
        y += 62;
    }
    if (ui_button(ui_id("set.more", kind), r_make(r.x, y + 6, ui_button_width(more), 36), more, BTN_NORMAL, 1)) app_show_addons(kind);
    return y + 62;
}

static float appearance(R r, float y) {
    y = settings_heading(r, y, T(THEMES), T(THEMES_HINT));
    y = choices(r, y, ADDON_THEME, T(MORE_THEMES)) + 14;

    y = settings_font(r, y) + 10;

    char s[200];
    y = settings_heading(r, y, T(TRANSLUCENCY), T(TRANSLUCENCY_HINT));
    float opacity = (float)setting_num("opacity", 1);
    int blur = setting_num("blur", 0) != 0;
    R row = r_make(r.x, y, r.w, 36);
    snprintf(s, sizeof(s), "%d%%", (int)(opacity * 100 + 0.5f));
    ui_text(r_left(&row, 200), T(OPACITY), FONT_BODY, theme.text, UI_LEFT);
    ui_text(r_right(&row, 52), s, FONT_BODY, theme.muted, UI_RIGHT);
    int moved = ui_slider(ui_id("set.opacity", 0), row, &opacity, 0.2f, 1);
    row = r_make(r.x, y + 40, r.w, 36);
    if (opacity < 0.999f) { /* with a solid window there is nothing to blur */
        moved |= ui_toggle(ui_id("set.blur", 0), r_right(&row, 48), &blur);
        ui_text(row, T(BLUR), FONT_BODY, theme.text, UI_LEFT);
        y += 40;
    }
    if (moved) {
        setting_set_num("opacity", opacity);
        setting_set_num("blur", blur);
        window_translucency(opacity, blur);
    }
    y += 62;

    return y;
}

static float option(R r, float y, const char *name, const char *label, const char *hint, int *on, int *changed) {
    R row = r_make(r.x, y, r.w, 30), text = row;
    *changed |= ui_toggle(ui_id(name, 0), r_right(&text, 48), on);
    ui_text(text, label, FONT_BODY, theme.text, UI_LEFT);
    y += 30;
    y += ui_text_wrap(r_make(r.x, y, r.w - 70, 0), hint, FONT_SMALL, theme.muted, 0);
    return y + 16;
}

static float reading(R r, float y) {
    int changed = 0, titles = setting_num("file_titles", 1) != 0, was = titles, real = setting_num("real_titles", 1) != 0, was_real = real;
    y = settings_heading(r, y, T(READING), NULL);
    y = option(r, y, "set.remember", T(REMEMBER), T(REMEMBER_HINT), &style.remember, &changed);
    y = option(r, y, "set.stats", T(STATISTICS), T(STATISTICS_HINT), &style.stats, &changed);
    y = option(r, y, "set.titles", T(FILE_TITLES), T(FILE_TITLES_HINT), &titles, &changed);
    if (titles) y = option(r, y, "set.titles.real", T(REAL_TITLES), T(REAL_TITLES_HINT), &real, &changed);
    if (titles != was) setting_set_num("file_titles", titles), books_changed();
    if (real != was_real) setting_set_num("real_titles", real), books_changed();
    if (changed) style_save();
    y = settings_defaults(r, y + 14);
    y = settings_heading(r, y + 14, T(READING_STYLE), T(READING_STYLE_HINT));
    return style_controls(r_make(r.x, y, K_MIN(r.w, 420), r.h), y, 1);
}

static float root_list(R r, float y, RootKind k) {
    for (int i = 0; i < roots_count(k); i++) {
        const wchar_t *path = roots_at(k, i);
        int hidden = k == ROOT_IN && roots_excluded(path); /* exclusion wins */
        R c = r_make(r.x, y, r.w, 46);
        ui_fill(c, theme.surface, 12);
        R in = r_inset(c, 12, 5);
        int remove = ui_icon_button(ui_id("set.root", i + k * 100), r_right(&in, 36), ICON_TRASH, T(REMOVE_FOLDER), 0);
        ui_icon(r_left(&in, 28), k == ROOT_OUT || hidden ? ICON_BLOCKED : ICON_FOLDER, 19, k == ROOT_OUT || hidden ? theme.muted : theme.accent);
        r_left(&in, 10);
        if (hidden) ui_text(r_right(&in, ui_text_width(T(BROWSE_IS_OUT), FONT_SMALL) + 12), T(BROWSE_IS_OUT), FONT_SMALL, theme.danger, UI_CENTER);
        char *u = k_wide_to_utf8(path);
        ui_text(in, u, FONT_BODY, hidden ? theme.muted : theme.text, UI_LEFT);
        k_free(u);
        y += 52;
        if (remove) {
            roots_remove(k, i);
            library_roots_changed();
            break;
        }
    }
    return y;
}

static float folders(R r, float y) {
    y = settings_heading(r, y, T(FOLDERS_IN), T(FOLDERS_HINT));
    int whole = roots_whole();
    R row = r_make(r.x, y, r.w, 36);
    if (ui_toggle(ui_id("set.whole", 0), r_right(&row, 48), &whole)) {
        roots_set_whole(whole);
        library_roots_changed();
    }
    ui_text(row, T(WHOLE_PC), FONT_STRONG, theme.text, UI_LEFT);
    y += 36;
    y += ui_text_wrap(r_make(r.x, y, r.w - 60, 0), T(WHOLE_PC_HINT), FONT_SMALL, theme.muted, 0) + 12;
    y = root_list(r, y, ROOT_IN);
    if (ui_button(ui_id("set.addfolder", 0), r_make(r.x, y + 6, ui_button_width(T(ADD_FOLDER)), 36), T(ADD_FOLDER), BTN_NORMAL, 1)) app_browse(BROWSE_LIBRARY);
    y = settings_heading(r, y + 66, T(FOLDERS_OUT), T(FOLDERS_OUT_HINT));
    y = root_list(r, y, ROOT_OUT);
    if (ui_button(ui_id("set.outfolder", 0), r_make(r.x, y + 6, ui_button_width(T(FOLDER_EXCLUDE)), 36), T(FOLDER_EXCLUDE), BTN_NORMAL, 1)) app_browse(BROWSE_LIBRARY);
    return settings_delete(r, y + 66);
}
static float extensions(R r, float y) {
    int n = 0;
    y = settings_updates(r, y);
    y = settings_heading(r, y, T(EXTENSIONS), T(EXTENSIONS_HINT));
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        if (a->kind != ADDON_EXTENSION) continue;
        n++;
        R c = r_make(r.x, y, r.w, 44);
        ui_icon(r_left(&c, 32), a->icon ? a->icon : ICON_EXTENSION, 22, theme.accent);
        r_left(&c, 6);
        int on = addon_enabled(a);
        if (ui_toggle(ui_id(a->id, 21), r_right(&c, 48), &on)) addon_enable(a->id, on);
        r_right(&c, 8);
        if (update_for(a) && !catalog_busy() && ui_button(ui_id(a->id, 22), r_center(r_right(&c, ui_button_width(T(UPDATE))), ui_button_width(T(UPDATE)), 34), T(UPDATE), BTN_PRIMARY, 1)) {
            update_install(a);
        }
        ui_text(c, a->name, FONT_HEADING, theme.text, UI_LEFT);
        y += 50;
        float h = extension_settings_draw(a->id, r_make(r.x, y, r.w, 0));
        if (h > 0) y += h;
        else if (extension_running(a->id)) ui_text(r_make(r.x + 38, y - 8, r.w, 22), T(EXTENSION_NO_SETTINGS), FONT_SMALL, theme.muted, UI_LEFT), y += 20;
        y += 18;
    }
    if (!n) {
        ui_text(r_make(r.x, y, r.w, 28), T(ADDONS_EMPTY), FONT_BODY, theme.muted, UI_LEFT);
        y += 40;
    }
    if (ui_button(ui_id("set.moreext", 0), r_make(r.x, y, ui_button_width(T(ADDONS)), 36), T(ADDONS), BTN_NORMAL, 1)) app_show_addons(ADDON_EXTENSION);
    y = settings_heading(r, y + 66, T(PLACE), T(PLACE_HINT));
    y = settings_place(r, y);
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), T(PLACE_COPY_HINT), FONT_SMALL, theme.muted, 0) + 14;
    if (ui_button(ui_id("place.again", 0), r_make(r.x, y, ui_button_width(T(PLACE_AGAIN)), 36), T(PLACE_AGAIN), BTN_QUIET, !place_changing())) addons_reload();
    return y + 56;
}

/* Where they are kept: also a step of the first run. */
float settings_place(R r, float y) {
    wchar_t *root = place_root();
    char *u = k_wide_to_utf8(root);
    R c = r_make(r.x, y, r.w, 50), in;
    ui_fill(c, theme.surface, 12);
    in = r_inset(c, 12, 6);
    if (place_changing()) ui_spinner(r_right(&in, 34), theme.accent);
    else if (ui_icon_button(ui_id("place.show", 0), r_right(&in, 36), ICON_FORWARD, T(SHOW_FOLDER), 0)) show_in_folder(root);
    ui_icon(r_left(&in, 28), ICON_FOLDER, 19, theme.accent);
    r_left(&in, 10);
    ui_text(in, u, FONT_BODY, theme.text, UI_LEFT);
    k_free(u);
    k_free(root);
    y += 60;
    float w = ui_button_width(T(PLACE_OTHER));
    int free_now = !place_changing() && !catalog_busy();
    if (ui_button(ui_id("place.other", 0), r_make(r.x, y, w, 36), T(PLACE_OTHER), BTN_NORMAL, free_now)) app_browse(BROWSE_PLACE);
    if (!place_is_usual() && ui_button(ui_id("place.usual", 0), r_make(r.x + w + 8, y, ui_button_width(T(PLACE_USUAL)), 36), T(PLACE_USUAL), BTN_QUIET, free_now)) place_change(NULL);
    return y + 52;
}

/* A page outside, that opens in the browser. */
static float about_link(R r, float y, const char *icon, const char *title, const char *hint, const char *url) {
    float h, th = ui_text_measure(r.w - 100, hint, FONT_SMALL, 0);
    R c = r_make(r.x, y, r.w, 44 + th), in = r_inset(c, 16, 10);
    if (ui_click(ui_id(url, 0), c, &h)) open_external(url);
    ui_fill(c, ui_mix(theme.surface, theme.raised, h), 13);
    ui_icon(r_left(&in, 28), icon, 21, theme.accent);
    r_left(&in, 10);
    ui_icon(r_right(&in, 24), ICON_FORWARD, 18, ui_mix(theme.muted, theme.text, h));
    ui_text(r_top(&in, 22), title, FONT_STRONG, theme.text, UI_LEFT);
    ui_text_wrap(in, hint, FONT_SMALL, theme.muted, 0);
    return y + c.h + 6;
}

static float about(R r, float y) {
    char s[200];
    R head = r_make(r.x, y, r.w, 0);
    ui_logo(r_make(r.x, y, 72, 72), theme.accent);
    r_left(&head, 92);
    head.y += 2;
    head.y += ui_text_wrap(head, T(ABOUT_WHAT), FONT_BODY, theme.text, 0) + 6;
    head.y += ui_text_wrap(head, T(ABOUT_PRIVATE), FONT_BODY, theme.muted, 0) + 6;
    head.y += ui_text_wrap(head, tr_fill(s, sizeof(s), T(ABOUT_TEXT), APP_VERSION, NULL), FONT_SMALL, theme.muted, 0);
    y = K_MAX(head.y, y + 72) + 24;
    y = about_link(r, y, ICON_CODE, T(ABOUT_CODE), T(ABOUT_CODE_HINT), LINK_HOME);
    y = about_link(r, y, ICON_TALK, T(ABOUT_ISSUES), T(ABOUT_ISSUES_HINT), LINK_ISSUES);

    float bw = ui_button_width(T(ABOUT_PATREON)), th = ui_text_measure(r.w - 80 - bw, T(ABOUT_SUPPORT_HINT), FONT_SMALL, 0);
    R c = r_make(r.x, y, r.w, 46 + th), in = r_inset(c, 16, 11);
    ui_fill(c, theme.accent_soft, 13);
    ui_icon(r_left(&in, 28), ICON_HEART, 21, theme.accent);
    r_left(&in, 10);
    if (ui_button(ui_id("about.support", 0), r_center(r_right(&in, bw), bw, 36), T(ABOUT_PATREON), BTN_PRIMARY, 1)) open_external(LINK_SUPPORT);
    ui_text(r_top(&in, 22), T(ABOUT_SUPPORT), FONT_STRONG, theme.text, UI_LEFT);
    in.w -= 10;
    ui_text_wrap(in, T(ABOUT_SUPPORT_HINT), FONT_SMALL, theme.muted, 0);
    return settings_program(r, y + c.h + 30);
}

void settings_show_program(void) { tab = TAB_ABOUT, scroll.y = scroll.target = 0; }
void settings_show_ai(void) { tab = TAB_AI, scroll.y = scroll.target = 0; }

void settings_draw(R r) {
    const char *names[TABS] = {T(APPEARANCE), T(READING), T(LANGUAGES), T(LIBRARY), T(WEB_TAB), T(AI_MODE), T(PERFORMANCE), T(EXTENSIONS), T(ABOUT)};
    static const char *const icons[TABS] = {ICON_THEME, ICON_TEXT, ICON_LANGUAGE, ICON_LIBRARY, ICON_SEARCH, ICON_COMPANION, ICON_GAUGE, ICON_EXTENSION, ICON_INFO};
    R side = r_inset(r_left(&r, 214), 14, 18);
    for (int k = 0; k < TABS; k++) {
        float h;
        R c = r_top(&side, 42);
        r_top(&side, 4);
        if (ui_click(ui_id("set.tab", k), c, &h)) tab = (Tab)k, scroll.y = scroll.target = 0;
        ui_fill(c, k == (int)tab ? theme.accent_soft : ui_alpha(theme.hover, h), 10);
        u32 fg = k == (int)tab ? theme.accent : ui_mix(theme.muted, theme.text, h);
        ui_icon(r_left(&c, 44), icons[k], 20, fg);
        ui_text(c, names[k], FONT_STRONG, fg, UI_LEFT);
    }
    u32 id = ui_id("set.scroll", 0);
    ui_scroll_begin(id, r, &scroll);
    R in = r_make(r.x + 18, r.y, K_MIN(r.w - 50, 640), r.h);
    float start = r.y + 20 - scroll.y, y = start;
    switch (tab) {
    case TAB_APPEARANCE: y = appearance(in, y); break;
    case TAB_READING: y = reading(in, y); break;
    case TAB_LANGUAGE: y = choices(in, settings_heading(in, y, T(LANGUAGES), T(LANGUAGES_HINT)), ADDON_LANGUAGE, T(MORE_LANGUAGES)); break;
    case TAB_LIBRARY: y = folders(in, y); break;
    case TAB_WEB: y = settings_web(in, y); break;
    case TAB_AI: y = settings_ai(in, y); break;
    case TAB_PERFORMANCE: y = settings_performance(in, y); break;
    case TAB_EXTENSIONS: y = extensions(in, y); break;
    default: y = about(in, y);
    }
    ui_scroll_end(id, r, &scroll, y - start + 50);
}
