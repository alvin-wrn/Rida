/* Searching the web: the engine, and rules that turn the text into a question. */
#include "core/i18n.h"
#include "core/websearch.h"
#include "ui/icon.h"
#include "views/settings_parts.h"

static float engines(R r, float y) {
    static char own[256];
    static int typing;
    const WebEngine *v;
    int n = web_engines(&v), mine = 1;
    float x = r.x;
    for (int i = 0; i <= n; i++) {
        int other = i == n, on = other ? mine || typing : !typing && !strcmp(web_engine(), v[i].url);
        const char *name = other ? T(WEB_OTHER) : v[i].name;
        float h, w = ui_text_width(name, FONT_BODY) + 30;
        if (on) mine = 0;
        if (x + w > r.x + r.w) x = r.x, y += 42;
        R c = r_make(x, y, w, 36);
        if (ui_click(ui_id("web.engine", i), c, &h)) {
            if (!other) web_engine_set(v[i].url);
            else if (!typing) k_strlcpy(own, web_engine(), sizeof(own));
            typing = other;
        }
        ui_fill(c, on ? theme.accent_soft : ui_mix(theme.surface, theme.raised, h), 10);
        ui_text(c, name, FONT_BODY, on ? theme.accent : theme.text, UI_CENTER);
        x += w + 6;
        if (other && on && !typing) k_strlcpy(own, web_engine(), sizeof(own)), typing = 1;
    }
    y += 46;
    if (typing) {
        if (ui_text_field(ui_id("web.own", 0), r_make(r.x, y, r.w, 38), own, sizeof(own), "https://example.com/search?q=%s", ICON_LANGUAGE) && web_address_valid(own))
            web_engine_set(own);
        y += 42;
        ui_text(r_make(r.x, y, r.w, 22), T(WEB_OTHER_HINT), FONT_SMALL, web_address_valid(own) ? theme.muted : theme.danger, UI_LEFT);
        y += 30;
    }
    return y;
}

/* A label and its field. */
static int field(R *c, const char *label, u32 id, char *buf, int size, const char *hint) {
    R row = r_top(c, 36);
    r_top(c, 6);
    ui_text(r_left(&row, 150), label, FONT_BODY, theme.muted, UI_LEFT);
    return ui_text_field(id, row, buf, size, hint, NULL);
}

float settings_web(R r, float y) {
    static char sample[200];
    int n, remove = -1, up = -1, changed = 0;
    y = settings_heading(r, y, T(WEB_ENGINE), T(WEB_ENGINE_HINT));
    y = engines(r, y) + 16;

    WebRule *v = web_rules(&n);
    y = settings_heading(r, y, T(WEB_RULES_TITLE), T(WEB_RULES_HINT));
    for (int i = 0; i < n; i++) {
        WebRule *w = &v[i];
        int bad = !web_rule_valid(w), lost = w->site[0] && !web_address_valid(w->site);
        char *q = sample[0] ? web_question(w, sample) : NULL;
        R card = r_make(r.x, y, r.w, 228 + (sample[0] || bad || lost ? 24.0f : 0));
        ui_fill(card, theme.surface, 13);
        R c = r_inset(card, 16, 12), top = r_top(&c, 38);
        r_top(&c, 6);
        if (ui_icon_button(ui_id("web.remove", i), r_right(&top, 34), ICON_TRASH, T(REMOVE), 0)) remove = i;
        if (i && ui_icon_button(ui_id("web.up", i), r_right(&top, 34), ICON_UP, T(WEB_FIRST), 0)) up = i;
        r_right(&top, 8);
        changed |= ui_text_field(ui_id("web.name", i), top, w->name, sizeof(w->name), T(WEB_NAME), NULL);
        changed |= field(&c, T(WEB_QUERY), ui_id("web.query", i), w->query, sizeof(w->query), T(WEB_EXAMPLE));
        changed |= field(&c, T(WEB_PATTERN), ui_id("web.pattern", i), w->pattern, sizeof(w->pattern), T(WEB_PATTERN_ANY));
        changed |= field(&c, T(WEB_SITE), ui_id("web.site", i), w->site, sizeof(w->site), T(WEB_SITE_USUAL));
        R row = r_top(&c, 32);
        changed |= ui_toggle(ui_id("web.auto", i), r_right(&row, 48), &w->automatic);
        ui_text(row, T(WEB_AUTOMATIC), FONT_BODY, theme.text, UI_LEFT);
        if (bad || lost) {
            ui_text(c, bad ? T(WEB_PATTERN_BAD) : T(WEB_OTHER_HINT), FONT_SMALL, theme.danger, UI_LEFT);
        } else if (sample[0]) {
            R line = c;
            ui_icon(r_left(&line, 22), q ? ICON_SEARCH : ICON_BLOCKED, 14, q ? theme.accent : theme.muted);
            ui_text(line, q ? q : T(WEB_NO_MATCH), FONT_SMALL, q ? theme.accent : theme.muted, UI_LEFT);
        }
        k_free(q);
        y += card.h + 10;
    }
    R row = r_make(r.x, y + 4, r.w, 36);
    if (ui_button(ui_id("web.add", 0), r_left(&row, ui_button_width(T(WEB_ADD))), T(WEB_ADD), BTN_NORMAL, n < WEB_RULES)) {
        WebRule *w = web_rule_add();
        if (w) {
            k_strlcpy(w->name, T(WEB_EXAMPLE_NAME), sizeof(w->name));
            k_strlcpy(w->query, T(WEB_EXAMPLE), sizeof(w->query));
            changed = 1;
        }
    }
    y += 56;
    if (n) {
        ui_text(r_make(r.x, y, r.w, 26), T(WEB_TRY), FONT_STRONG, theme.text, UI_LEFT);
        ui_text_field(ui_id("web.sample", 0), r_make(r.x, y + 30, r.w, 38), sample, sizeof(sample), T(WEB_TRY_HINT), ICON_EDIT);
        y += 82;
    }
    y += ui_text_wrap(r_make(r.x, y, r.w, 0), T(WEB_SYNTAX), FONT_SMALL, theme.muted, 0) + 10;
    if (changed) web_rules_changed();
    if (up > 0) {
        WebRule t = v[up];
        v[up] = v[up - 1];
        v[up - 1] = t;
        web_rules_changed();
    }
    if (remove >= 0) web_rule_remove(remove);
    if (up > 0 || remove >= 0) ui_focus(0); /* the fields are numbered: the caret would be in another rule */
    return y;
}
