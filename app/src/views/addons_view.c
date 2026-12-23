/* Finding, installing and removing add-ons. Each kind has its own section. */
#include "addons/addons.h"
#include "addons/extensions.h"
#include "addons/guard.h"
#include "addons/updates.h"
#include "core/i18n.h"
#include "ui/icon.h"
#include "views/settings_parts.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

static AddonKind kind = ADDON_FORMAT;
static char query[96], detail[64];
static UiScroll list_scroll, page_scroll;

const char *kind_name(AddonKind k) {
    switch (k) {
    case ADDON_FORMAT: return T(FORMATS);
    case ADDON_THEME: return T(THEMES);
    case ADDON_LANGUAGE: return T(LANGUAGES);
    default: return T(EXTENSIONS);
    }
}

static const char *kind_hint(AddonKind k) {
    switch (k) {
    case ADDON_FORMAT: return T(FORMATS_HINT);
    case ADDON_THEME: return T(THEMES_HINT);
    case ADDON_LANGUAGE: return T(LANGUAGES_HINT);
    default: return T(EXTENSIONS_HINT);
    }
}

static int waiting; /* only those with a newer version */

void addons_show_updates(void) {
    addons_show_kind(kind);
    waiting = 1;
}

void addons_show_kind(AddonKind k) {
    kind = k;
    waiting = 0;
    detail[0] = query[0] = 0;
    list_scroll.y = list_scroll.target = 0;
}

void theme_preview(R r, const u32 c[5]) {
    ui_fill(r, c[0], 7);
    R in = r_inset(r, r.w * 0.1f, r.h * 0.16f), side = r_left(&in, in.w * 0.34f);
    ui_fill(side, c[1], 4);
    r_left(&in, r.w * 0.06f);
    ui_fill(r_make(in.x, in.y, in.w, r.h * 0.12f), c[2], 2);
    ui_fill(r_make(in.x, in.y + r.h * 0.22f, in.w * 0.7f, r.h * 0.12f), ui_alpha(c[2], 0.5f), 2);
    ui_fill(r_make(in.x, in.y + r.h * 0.46f, in.w * 0.55f, r.h * 0.2f), c[3], 3);
}

/* Buttons for what can be done with an add-on, right-aligned in r. */
static void actions(R r, const Addon *a) {
    const Addon *inst = addons_find(a->id);
    Addon *cat = catalog_find(a->id);
    u32 id = ui_id(a->id, 77);
    r = r_center(r, r.w, 34);
    if (cat && cat->busy) {
        R p = r_right(&r, 110);
        ui_progress(r_center(p, 110, 6), cat->size > 0 ? (float)((double)cat->received / cat->size) : 0);
        ui.animating = 1;
        return;
    }
    if (!inst) {
        if (cat && ui_button(id, r_right(&r, ui_button_width(T(INSTALL))), T(INSTALL), BTN_PRIMARY, 1)) catalog_install(cat, 0);
        return;
    }
    if (cat && version_compare(cat->version, inst->version) > 0) {
        if (ui_button(id + 1, r_right(&r, ui_button_width(T(UPDATE))), T(UPDATE), BTN_PRIMARY, 1)) catalog_install(cat, addon_in_use(inst));
        r_right(&r, 8);
    }
    if (inst->kind == ADDON_THEME || inst->kind == ADDON_LANGUAGE) {
        if (addon_in_use(inst)) {
            float w = ui_text_width(T(IN_USE), FONT_STRONG) + 28;
            R c = r_right(&r, w);
            ui_icon(r_left(&c, 22), ICON_CHECK, 18, theme.accent);
            ui_text(c, T(IN_USE), FONT_STRONG, theme.accent, UI_LEFT);
        } else if (ui_button(id + 2, r_right(&r, ui_button_width(T(USE))), T(USE), BTN_NORMAL, 1)) {
            addon_use(inst->id);
        }
        r_right(&r, 8);
    }
    AddonKind k = inst->kind;
    if (k == ADDON_FORMAT || k == ADDON_EXTENSION) {
        int on = addon_enabled(inst);
        R t = r_right(&r, 48);
        if (r_has(t, ui.mx, ui.my)) ui_tooltip(t, on ? T(TURN_OFF) : T(TURN_ON));
        if (ui_toggle(id + 4, t, &on) && !addon_enable(inst->id, on)) ui_toast(T(NEED_ONE_FORMAT));
        r_right(&r, 8);
    }
    if (ui_icon_button(id + 3, r_right(&r, 34), ICON_TRASH, T(REMOVE), 0) && !addon_remove(inst->id))
        ui_toast(k == ADDON_FORMAT ? T(NEED_ONE_FORMAT) : k == ADDON_THEME ? T(NEED_ONE_THEME) : T(NEED_ONE_LANGUAGE));
}

static const char *subtitle(const Addon *a, char *buf, size_t size) {
    char ext[160] = "";
    if (a->kind != ADDON_FORMAT || !a->nextensions) return addon_description(a);
    for (int i = 0; i < a->nextensions; i++) {
        size_t n = strlen(ext);
        snprintf(ext + n, sizeof(ext) - n, "%s.%s", i ? ", " : "", a->extensions[i]);
    }
    return tr_fill(buf, size, T(OPENS), ext, NULL);
}

static void row(R r, const Addon *a) {
    float h;
    char s[256];
    R act = r, in = r_inset(r, 16, 12);
    act = r_right(&act, 230);
    act.w -= 16;
    /* the buttons are on top: a click there is not a click on the row */
    int over = r_has(act, ui.mx, ui.my);
    ui.blocked += over;
    int click = ui_click(ui_id(a->id, 5), r, &h);
    ui.blocked -= over;
    ui_fill(r, ui_mix(theme.surface, theme.raised, h), 13);
    R pic = r_left(&in, 52);
    const Addon *inst = addons_find(a->id);
    int off = inst && !addon_enabled(inst);
    if (a->kind == ADDON_THEME) {
        theme_preview(r_center(pic, 52, 38), a->preview);
    } else {
        ui_fill(r_center(pic, 44, 44), off ? theme.active : theme.accent_soft, 11);
        ui_icon(pic, a->icon ? a->icon : addon_kind_icon(a->kind), 24, off ? theme.muted : theme.accent);
    }
    r_left(&in, 14);
    in.w -= 222;
    R t = r_top(&in, in.h / 2);
    float nw = K_MIN(ui_text_width(a->name, FONT_STRONG) + 10, t.w);
    ui_text(r_left(&t, nw), a->name, FONT_STRONG, off ? theme.muted : theme.text, UI_LEFT);
    if (query[0]) ui_text(t, kind_name(a->kind), FONT_SMALL, theme.accent, UI_LEFT);
    int held = inst && a->kind == ADDON_EXTENSION ? guard_worst(a->id) : 0;
    if (held) {
        char ms[16];
        snprintf(ms, sizeof(ms), "%d", held);
        ui_text(in, tr_fill(s, sizeof(s), T(EXTENSION_SLOW_ROW), ms, NULL), FONT_SMALL, theme.danger, UI_LEFT);
    } else {
        ui_text(in, subtitle(a, s, sizeof(s)), FONT_SMALL, theme.muted, UI_LEFT);
    }
    actions(act, a);
    if (click) {
        k_strlcpy(detail, a->id, sizeof(detail));
        page_scroll.y = page_scroll.target = 0;
    }
}

static int has(const char *s, const char *q) {
    size_t n = strlen(q);
    for (; *s; s++)
        if (!k_strnicmp(s, q, n)) return 1;
    return 0;
}

static int matches(const Addon *a) {
    if (waiting && !query[0]) {
        const Addon *inst = addons_find(a->id);
        return inst && update_for(inst);
    }
    if (!query[0]) return a->kind == kind;
    if (has(a->name, query) || has(a->id, query) || has(addon_description(a), query) || has(a->author, query)) return 1;
    for (int i = 0; i < a->nextensions; i++)
        if (has(a->extensions[i], query)) return 1;
    return 0;
}

static void list(R r) {
    u32 id = ui_id("addons.list", 0);
    float start = r.y - list_scroll.y, y = start;
    int n = 0;
    ui_scroll_begin(id, r, &list_scroll);
    y = updates_banner(r_make(r.x, y, r.w - 16, r.h), y);
    for (int pass = 0; pass < 2; pass++) { /* the catalog, then what is only installed */
        int count = pass ? addons_count() : catalog_count();
        for (int i = 0; i < count; i++) {
            const Addon *a = pass ? addons_at(i) : catalog_at(i);
            if ((pass && catalog_find(a->id)) || !matches(a)) continue;
            R c = r_make(r.x, y, r.w - 16, 72);
            if (ui_visible(c)) row(c, a);
            y += 80;
            n++;
            if (pass && count != addons_count()) break; /* it was just removed */
        }
    }
    if (kind == ADDON_EXTENSION && !waiting && !query[0] && n) {
        ui_text(r_make(r.x + 4, y + 6, r.w, 24), T(EXTENSION_TRUST), FONT_SMALL, theme.muted, UI_LEFT);
        y += 36;
    }
    ui_scroll_end(id, r, &list_scroll, y - start + 20);
    if (n) return;
    R c = r_center(r, r.w, 120);
    if (catalog_state() == CATALOG_LOADING) {
        ui_spinner(c, theme.accent);
    } else {
        ui_text(r_top(&c, 30), catalog_state() == CATALOG_ERROR ? T(CATALOG_ERROR) : T(ADDONS_EMPTY), FONT_BODY, theme.muted, UI_CENTER);
        if (catalog_state() == CATALOG_ERROR) {
            r_top(&c, 10);
            if (ui_button(ui_id("addons.retry", 0), r_center(r_top(&c, 36), ui_button_width(T(RETRY)), 36), T(RETRY), BTN_NORMAL, 1)) catalog_refresh();
        }
    }
}

static void page(R r, const Addon *a) {
    u32 id = ui_id("addons.page", 0);
    char s[256];
    R head = r_top(&r, 92);
    if (ui_icon_button(ui_id("addons.back", 0), r_center(r_left(&head, 40), 36, 36), ICON_BACK, T(BACK), 0) || ui_key(VK_ESCAPE, 0)) {
        detail[0] = 0;
        return;
    }
    r_left(&head, 10);
    R pic = r_left(&head, 64);
    if (a->kind == ADDON_THEME) theme_preview(r_center(pic, 64, 46), a->preview);
    else ui_fill(r_center(pic, 58, 58), theme.accent_soft, 14), ui_icon(pic, a->icon ? a->icon : addon_kind_icon(a->kind), 32, theme.accent);
    r_left(&head, 16);
    actions(r_right(&head, 250), a);
    head = r_center(head, head.w, 56);
    ui_text(r_top(&head, 32), a->name, FONT_TITLE, theme.text, UI_LEFT);
    char by[128];
    tr_fill(by, sizeof(by), T(BY_AUTHOR), a->author, NULL);
    snprintf(s, sizeof(s), "%s  \xC2\xB7  %s  \xC2\xB7  %s", kind_name(a->kind), a->version, by);
    ui_text(head, s, FONT_SMALL, theme.muted, UI_LEFT);

    r_top(&r, 8);
    ui_scroll_begin(id, r, &page_scroll);
    float start = r.y - page_scroll.y, y = start, w = K_MIN(r.w - 24, 760);
    y += ui_text_wrap(r_make(r.x, y, w, 0), addon_description(a), FONT_BODY, theme.text, 0) + 14;
    if (a->kind == ADDON_EXTENSION && addons_find(a->id)) {
        float h = extension_settings_draw(a->id, r_make(r.x, y, K_MIN(w, 560), 0));
        y += h > 0 ? h + 18 : 0;
    }
    Addon *cat = catalog_find(a->id);
    const char *md = cat ? catalog_readme(cat) : "";
    if (!md) ui_spinner(r_make(r.x, y, w, 120), theme.accent);
    else if (*md) y += markdown_draw(r_make(r.x, y, w, 0), md, catalog_readme_base(cat));
    ui_scroll_end(id, r, &page_scroll, y - start + 40);
}

void addons_draw(R r) {
    if (catalog_state() == CATALOG_IDLE) catalog_refresh();
    R side = r_inset(r_left(&r, 214), 14, 18);
    for (int k = 0; k < ADDON_KINDS; k++) {
        float h;
        R c = r_top(&side, 42);
        r_top(&side, 4);
        int on = k == (int)kind && !waiting && !query[0];
        if (ui_click(ui_id("addons.kind", k), c, &h)) addons_show_kind((AddonKind)k);
        ui_fill(c, on ? theme.accent_soft : ui_alpha(theme.hover, h), 10);
        u32 fg = on ? theme.accent : ui_mix(theme.muted, theme.text, h);
        ui_icon(r_left(&c, 44), addon_kind_icon((AddonKind)k), 20, fg);
        ui_text(c, kind_name((AddonKind)k), FONT_STRONG, fg, UI_LEFT);
    }
    int news = updates_count();
    if (!news) waiting = 0;
    if (news) {
        float h;
        char s[16];
        r_top(&side, 12);
        R c = r_top(&side, 42);
        if (ui_click(ui_id("addons.updates", 0), c, &h)) addons_show_updates();
        ui_fill(c, waiting ? theme.accent_soft : ui_alpha(theme.hover, h), 10);
        ui_icon(r_left(&c, 44), ICON_DOWNLOAD, 20, theme.accent);
        snprintf(s, sizeof(s), "%d", news);
        ui_text(r_right(&c, 34), s, FONT_SMALL, theme.accent, UI_CENTER);
        ui_text(c, T(UPDATES), FONT_STRONG, theme.accent, UI_LEFT);
    }
    r = r_inset(r, 18, 0);
    if (detail[0] && (ui_key(VK_BROWSER_BACK, 0) || ui_key(VK_LEFT, 4))) detail[0] = 0;
    const Addon *a = detail[0] ? catalog_find(detail) : NULL;
    if (!a && detail[0]) a = addons_find(detail);
    if (a) {
        page(r, a);
        return;
    }
    detail[0] = 0;
    R head = r_inset(r_top(&r, 90), 0, 18);
    if (ui_icon_button(ui_id("addons.refresh", 0), r_center(r_right(&head, 38), 36, 36), ICON_REFRESH, T(RETRY), 0)) catalog_refresh(), addons_reload();
    r_right(&head, 8);
    R field = r_right(&head, K_MIN(280, head.w * 0.5f));
    if (ui_text_field(ui_id("addons.search", 0), r_center(field, field.w, 38), query, sizeof(query), T(ADDONS_SEARCH), ICON_SEARCH))
        list_scroll.y = list_scroll.target = 0;
    ui_text(r_top(&head, 32), query[0] ? T(ADDONS) : waiting ? T(UPDATES) : kind_name(kind), FONT_TITLE, theme.text, UI_LEFT);
    ui_text(head, query[0] || waiting ? "" : kind_hint(kind), FONT_BODY, theme.muted, UI_LEFT);
    list(r);
}
