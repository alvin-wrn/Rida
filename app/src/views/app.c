/* The main window: title bar with the navigation, and the current view. */
#include "addons/extensions.h"
#include "addons/formats.h"
#include "ai/ai.h"
#include "addons/updates.h"
#include "core/i18n.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/bin.h"
#include "library/inspect.h"
#include "library/library.h"
#include "platform/window.h"
#include "program/program.h"
#include "ui/icon.h"
#include "ui/titlebar.h"
#include "views/agent_state.h"
#include "views/reader.h"
#include "views/reading_style.h"
#include "views/views.h"

#include <stdio.h>

static ViewId view = VIEW_LIBRARY, before_browser;
static char ext_key[160];
static int in_setup = -1;

void app_go(ViewId v) {
    if (v != view && view == VIEW_READER) reader_left();
    view = v;
    ui_focus(0);
    ui_redraw();
}

void app_open_document(const wchar_t *path) {
    reader_open(path);
    app_go(VIEW_READER);
}

void app_browse(BrowseMode mode) {
    if (view != VIEW_BROWSER) before_browser = view;
    browser_start(mode);
    app_go(VIEW_BROWSER);
}

void app_browse_end(void) { app_go(before_browser); }

void app_show_book(Book *b) {
    book_view_show(b);
    app_go(VIEW_BOOK);
}

void app_show_addons(AddonKind kind) {
    addons_show_kind(kind);
    app_go(VIEW_ADDONS);
}

ViewId app_view(void) { return view; }

void app_show_ai(void) {
    settings_show_ai();
    app_go(VIEW_SETTINGS);
}

/* While somebody can look, it is seen. */
static void companion(R r, int apart) {
    char s[160];
    int busy;
    float h;
    const char *who = ai_guest(&busy);
    int part = ai_level() == AI_PART, here = ai_agent() > AGENT_AWAY;
    u32 id = ui_id("ai.mark", 0);
    float glow = ui_anim(ui_id("ai.glow", 0), busy ? 1.0f : 0.0f, 10);
    if (ui_click(id, r, &h)) app_show_ai();
    if (apart) ui_fill(r, ui_alpha(theme.raised, 0.85f), 9);
    ui_fill(r, ui_alpha(theme.accent, 0.10f * h + 0.28f * glow), 9);
    if (part && ai_agent() == AGENT_THINKING && talk_taken()) agent_dots(r, 5, theme.accent);
    else ui_icon(r, ICON_COMPANION, 19, here ? theme.accent : theme.muted);
    if (part && ai_agent() == AGENT_LISTENING) ui_fill(r_make(r.x + r.w / 2 + 6, r.y + r.h / 2 - 11, 7, 7), theme.accent, 3.5f);
    if (ui.hot != id) return;
    if (part && who) {
        snprintf(s, sizeof(s), "%.70s: %s", who, agent_says());
        ui_tooltip(r, s);
    } else ui_tooltip(r, busy ? tr_fill(s, sizeof(s), T(AI_TIP_WITH), who, NULL) : T(AI_TIP));
}

void app_show_updates(void) {
    addons_show_updates();
    app_go(VIEW_ADDONS);
}

/* The mouse has buttons for this, and so do some keyboards. */
static void back_and_forward(void) {
    if (ui_key(VK_BROWSER_BACK, 0) || ui_key(VK_LEFT, 4)) {
        if (view == VIEW_BROWSER) app_browse_end();
        else if (view != VIEW_LIBRARY) app_go(VIEW_LIBRARY);
    }
    if ((ui_key(VK_BROWSER_FORWARD, 0) || ui_key(VK_RIGHT, 4)) && view == VIEW_LIBRARY && reader_active()) app_go(VIEW_READER);
}

void app_setup_finished(void) {
    in_setup = 0;
    view = VIEW_LIBRARY;
    setting_set("setup", "done");
    settings_save();
    window_reshape(1180, 780, 1);
    formats_update();
    library_init();
    extensions_start_all();
    extensions_emit_text(RIDA_EVENT_APP_READY, NULL);
}

/* How many of something are waiting, on the corner of an icon. */
static void badge(R icon, int n) {
    char s[8];
    if (n < 1) return;
    snprintf(s, sizeof(s), n > 9 ? "9+" : "%d", n);
    R b = r_make(icon.x + icon.w - 9, icon.y + 3, 14, 14);
    ui_fill(b, theme.accent, 7.5f);
    UiFont f = {9.5f, 600, 0, 0};
    ui_text(b, s, f, theme.on_accent, UI_CENTER);
}

static int nav(R *in, const char *name, const char *icon, const char *label, int selected, int compact, int waiting) {
    float h, w = compact ? 40 : 46 + ui_text_width(label, FONT_BODY);
    u32 id = ui_id(name, 0);
    R r = r_inset(r_left(in, w), 2, 7);
    int click = ui_click(id, r, &h);
    titlebar_widget(r);
    ui_fill(r, selected ? theme.accent_soft : ui_alpha(theme.hover, h), 8);
    u32 c = selected ? theme.accent : ui_mix(theme.muted, theme.text, h);
    if (compact) {
        ui_icon(r, icon, 19, c);
        badge(r_center(r, 24, r.h), waiting);
        if (ui.hot == id) ui_tooltip(r, label);
        return click;
    }
    ui_icon(r_make(r.x + 6, r.y, 24, r.h), icon, 18, c);
    badge(r_make(r.x + 3, r.y - 1, 24, r.h), waiting);
    ui_text(r_make(r.x + 33, r.y, r.w - 36, r.h), label, FONT_BODY, c, UI_LEFT);
    return click;
}

/* An installed set that changed affects what the library can list. */
static void follow_addons(void) {
    static u32 seen;
    static Theme last;
    if (seen != addons_generation()) {
        if (seen) {
            formats_update();
            library_rescan();
            reader_formats_changed();
        }
        seen = addons_generation();
    }
    if (memcmp(&last, &theme, sizeof(theme))) {
        last = theme;
        reader_theme_changed();
    }
}

void app_frame(void) {
    R r = r_make(0, 0, ui.w, ui.h);
    if (in_setup < 0) in_setup = setup_needed();
    settings_save_later();
    books_save_later();
    if (in_setup) {
        titlebar(&r, NULL);
        if (view == VIEW_BROWSER) browser_draw(r); /* the folder of add-ons */
        else setup_draw(r);
        return;
    }
    follow_addons();
    catalog_follow_language();
    updates_step();
    program_step();
    trash_step();
    inspect_step();

    /* shortcuts that work everywhere */
    if (ui_key('O', 1)) app_browse(BROWSE_DOCUMENT);
    if (ui_key('L', 1)) app_go(VIEW_LIBRARY);
    if (ui_key(VK_OEM_COMMA, 1)) app_go(VIEW_SETTINGS);
    const char *want = extension_requested_view();
    ExtView pages[8], side[8];
    int npages = extension_views(RIDA_VIEW_PAGE, pages, 8);
    if (want) {
        int ns = extension_views(RIDA_VIEW_SIDEBAR, side, 8);
        for (int i = 0; i < npages; i++)
            if (!strcmp(pages[i].key, want)) {
                k_strlcpy(ext_key, want, sizeof(ext_key));
                app_go(VIEW_EXTENSION);
            }
        for (int i = 0; i < ns; i++)
            if (!strcmp(side[i].key, want)) {
                reader_show_panel(want);
                app_go(VIEW_READER);
            }
    }

    /* put away while reading, it comes back when the pointer goes there */
    int away = view == VIEW_READER && reader_quiet() && !(ui.my >= 0 && ui.my < TITLEBAR_HEIGHT);
    if (away && !window_is_fullscreen()) {
        ui_ground(r_top(&r, TITLEBAR_HEIGHT), reader_ground());
    } else if (!window_is_fullscreen()) {
        int logo = 0, compact = ui.w < 820 + 120 * (float)npages;
        R in = titlebar(&r, &logo);
        if (logo) app_go(VIEW_LIBRARY);
        if (nav(&in, "nav.library", ICON_LIBRARY, T(LIBRARY), view == VIEW_LIBRARY || view == VIEW_BOOK, compact, 0)) app_go(VIEW_LIBRARY);
        if (reader_active() && nav(&in, "nav.reader", ICON_BOOK, T(READING), view == VIEW_READER, compact, 0)) app_go(VIEW_READER);
        for (int i = 0; i < npages; i++) {
            char name[200] = "nav.";
            k_strlcpy(name + 4, pages[i].key, sizeof(name) - 4);
            int sel = view == VIEW_EXTENSION && !strcmp(ext_key, pages[i].key);
            if (nav(&in, name, pages[i].icon ? pages[i].icon : ICON_EXTENSION, pages[i].title, sel, compact, 0)) {
                k_strlcpy(ext_key, pages[i].key, sizeof(ext_key));
                app_go(VIEW_EXTENSION);
            }
        }
        if (nav(&in, "nav.addons", ICON_ADDONS, T(ADDONS), view == VIEW_ADDONS, compact, updates_count())) app_go(VIEW_ADDONS);
        if (nav(&in, "nav.settings", ICON_SETTINGS, T(SETTINGS), view == VIEW_SETTINGS, compact, program_waiting())) {
            if (program_waiting() && view != VIEW_SETTINGS) settings_show_program(); /* what the number is about */
            app_go(VIEW_SETTINGS);
        }
        /* commands of extensions live next to the navigation */
        ExtCommand cmds[6];
        int n = extension_commands(RIDA_PLACE_MENU, cmds, 6), run = -1;
        for (int i = 0; i < n && in.w > 240; i++) {
            float h, w = cmds[i].icon ? 40 : ui_text_width(cmds[i].title, FONT_BODY) + 24;
            R c = r_inset(r_left(&in, w), 2, 7);
            if (cmds[i].icon) {
                if (ui_icon_button(ui_id("nav.cmd", i), c, cmds[i].icon, cmds[i].title, cmds[i].selected)) run = i;
                titlebar_widget(c);
                continue;
            }
            if (ui_click(ui_id("nav.cmd", i), c, &h)) run = i;
            titlebar_widget(c);
            ui_fill(c, ui_alpha(theme.hover, h), 8);
            ui_text(c, cmds[i].title, FONT_BODY, ui_mix(theme.muted, theme.text, h), UI_CENTER);
        }
        if (ai_on()) {
            R mark = r_inset(r_right(&in, 40), 2, 7);
            companion(mark, 0);
            titlebar_widget(mark);
        }
        if (view == VIEW_READER) ui_text(r_inset(in, 16, 0), reader_title(), FONT_SMALL, theme.muted, UI_RIGHT);
        if (run >= 0) extension_run(cmds[run]);
    }

    switch (view) {
    case VIEW_LIBRARY: library_draw(r); break;
    case VIEW_READER: reader_draw(r); break;
    case VIEW_BOOK: book_draw(r); break;
    case VIEW_ADDONS: addons_draw(r); break;
    case VIEW_SETTINGS: settings_draw(r); break;
    case VIEW_BROWSER:
        browser_draw(r);
        break;
    case VIEW_EXTENSION: {
        int shown = 0;
        for (int i = 0; i < npages; i++)
            if (!strcmp(pages[i].key, ext_key)) {
                R c = r_center(r, K_MIN(r.w, 860), r.h);
                extension_view_draw(pages[i], c);
                shown = 1;
            }
        if (!shown) app_go(VIEW_LIBRARY);
        break;
    }
    }
    if (ai_on() && (away || window_is_fullscreen())) companion(r_make(ui.w - 58, 10, 32, 32), 1);
    extension_shortcuts();
    back_and_forward();
    ai_step();
    style_tint(r_make(0, 0, ui.w, ui.h));
}
