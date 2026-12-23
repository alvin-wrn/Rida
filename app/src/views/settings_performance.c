/* What draws the interface: a graphics card or the processor. */
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/settings.h"
#include "render/gfx.h"
#include "ui/icon.h"
#include "views/settings_parts.h"

#include <stdio.h>

static int choice(R r, const char *id, int index, const char *icon, const char *title, const char *hint, int on) {
    float h;
    int click = ui_click(ui_id(id, index), r, &h);
    ui_fill(r, on ? theme.accent_soft : ui_mix(theme.surface, theme.raised, h), 12);
    R in = r_inset(r, 14, 9);
    if (on) ui_icon(r_right(&in, 28), ICON_CHECK, 20, theme.accent);
    ui_icon(r_left(&in, 30), icon, 21, on ? theme.accent : theme.muted);
    r_left(&in, 12);
    ui_text(r_top(&in, in.h / 2), title, FONT_STRONG, theme.text, UI_LEFT);
    ui_text(in, hint, FONT_SMALL, theme.muted, UI_LEFT);
    return click;
}

float settings_performance(R r, float y) {
    const GfxAdapter *v;
    char s[240], n[32];
    int cards = gfx_adapters(&v), mode = (int)setting_num("renderer", GFX_AUTO), known = 0;
    const char *gpu = setting("renderer.gpu", "");
    for (int i = 0; i < cards; i++) known |= !strcmp(v[i].key, gpu);
    if (mode == GFX_GPU && !known) mode = GFX_AUTO; /* that card is gone */

    y = settings_heading(r, y, T(PERFORMANCE), T(PERFORMANCE_HINT));
    const char *now = gfx_adapter()[0] ? gfx_adapter() : T(PROCESSOR);
    /* asked now and then: it goes through every card and screen */
    static const GfxAdapter *automatic;
    static double asked = -10;
    if (ui.time - asked > 2) automatic = gfx_automatic(), asked = ui.time;
    int picked = 0;
    if (choice(r_make(r.x, y, r.w, 60), "perf.auto", 0, ICON_AUTO, T(RENDER_AUTO), tr_fill(s, sizeof(s), T(RENDER_AUTO_HINT), automatic ? automatic->name : T(PROCESSOR), NULL), mode == GFX_AUTO)) {
        setting_set_num("renderer", GFX_AUTO);
        picked = 1;
    }
    y += 66;
    for (int i = 0; i < cards; i++) {
        const char *what = v[i].saver && v[i].fast ? T(GPU_ONLY) : v[i].saver ? T(GPU_SAVER) : v[i].fast ? T(GPU_FAST) : T(GPU_OTHER);
        snprintf(n, sizeof(n), v[i].memory >= 1 << 30 ? "%.0f GB" : "%.0f MB", (double)v[i].memory / (v[i].memory >= 1 << 30 ? 1 << 30 : 1 << 20));
        snprintf(s, sizeof(s), "%s  \xC2\xB7  %s", what, n);
        if (choice(r_make(r.x, y, r.w, 60), "perf.gpu", i, ICON_GPU, v[i].name, s, mode == GFX_GPU && !strcmp(v[i].key, gpu))) {
            setting_set_num("renderer", GFX_GPU);
            setting_set("renderer.gpu", v[i].key);
            picked = 1;
        }
        y += 66;
    }
    if (choice(r_make(r.x, y, r.w, 60), "perf.cpu", 0, ICON_CPU, T(PROCESSOR), T(PROCESSOR_HINT), mode == GFX_CPU)) {
        setting_set_num("renderer", GFX_CPU);
        picked = 1;
    }
    if (picked) {
        gfx_choose((GfxMode)(int)setting_num("renderer", GFX_AUTO), setting("renderer.gpu", NULL));
        ui_redraw();
    }
    y += 80;

    const GfxStats *g = gfx_stats();
    y = settings_heading(r, y, T(RIGHT_NOW), NULL);
    snprintf(n, sizeof(n), "%d", jobs_workers());
    struct { const char *name; char value[160]; } line[4];
    line[0].name = T(DRAWN_BY);
    snprintf(line[0].value, sizeof(line[0].value), "%s%s%s", now, gfx_adapter()[0] ? "  \xC2\xB7  " : "", gfx_adapter()[0] ? gfx_name() : "");
    line[1].name = T(POWER);
    snprintf(line[1].value, sizeof(line[1].value), "%s", gfx_on_battery() ? T(POWER_SAVING) : T(POWER_PLUGGED));
    line[2].name = T(BACKGROUND_THREADS);
    snprintf(line[2].value, sizeof(line[2].value), "%s", n);
    line[3].name = T(FRAMES);
    snprintf(line[3].value, sizeof(line[3].value), "%u / %u", g->frames, g->frames + g->skipped);
    for (int i = 0; i < 4; i++) {
        R row = r_make(r.x, y, r.w, 28);
        ui_text(r_left(&row, 230), line[i].name, FONT_BODY, theme.muted, UI_LEFT);
        ui_text(row, line[i].value, FONT_BODY, theme.text, UI_LEFT);
        y += 28;
    }
    return y + 10;
}
