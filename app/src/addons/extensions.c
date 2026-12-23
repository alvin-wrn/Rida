#include "addons/ext_state.h"

#include "addons/addons.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "views/reader_layers.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Pointers, because each RidaApp lives inside and must never move. */
static Ext *exts[64];
static int count;

/* ---- life cycle ---- */

static Ext *find(const char *id) {
    for (int i = 0; i < count; i++)
        if (!strcmp(exts[i]->id, id)) return exts[i];
    return NULL;
}

int extension_running(const char *id) {
    Ext *e = find(id);
    return e && e->running;
}

void extension_start(const char *id) {
    char key[128];
    const Addon *a = addons_find(id);
    snprintf(key, sizeof(key), "off.%s", id);
    if (!a || a->kind != ADDON_EXTENSION || setting(key, NULL)) return;
    extension_stop(id); /* an update replaces the running version */
    Ext *e = find(id);
    if (!e) {
        if (count == K_COUNT(exts)) return;
        e = exts[count++] = k_alloc(sizeof(*e));
        k_strlcpy(e->id, id, sizeof(e->id));
    }
    wchar_t *dir = addon_dir(a), *dll = path_join_utf8(dir, a->entry);
    HMODULE m = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    k_free(dll);
    k_free(dir);
    RidaExtensionEntry entry = m ? (RidaExtensionEntry)(void (*)(void))GetProcAddress(m, RIDA_EXTENSION_ENTRY_NAME) : NULL;
    const RidaExtension *x = entry ? entry(RIDA_EXTENSION_ABI) : NULL;
    int ok = x && x->abi == RIDA_EXTENSION_ABI && x->id && !strcmp(x->id, id) && x->load;
    if (ok) {
        ext_api(e);
        e->api = x;
        ok = x->load(&e->app);
    }
    e->running = ok;
    app_log("extension %s: %s", id, ok ? "running" : "failed");
    if (!ok) {
        char text[200];
        ext_forget(e);
        ui_toast(tr_fill(text, sizeof(text), T(EXTENSION_FAILED), a->name, NULL));
    }
}

/* The DLL stays in memory: it may own threads or pending async work. */
void extension_stop(const char *id) {
    Ext *e = find(id);
    if (!e || !e->running) return;
    e->running = 0;
    if (e->api->unload) e->api->unload();
    ext_forget(e);
}

void extensions_start_all(void) {
    for (int i = 0; i < addons_count(); i++)
        if (addons_at(i)->kind == ADDON_EXTENSION) extension_start(addons_at(i)->id);
}

void extensions_stop_all(void) {
    for (int i = 0; i < count; i++) extension_stop(exts[i]->id);
}

/* ---- events ---- */

int extensions_emit(const RidaEvent *ev) {
    int handled = 0;
    for (int i = 0; i < count; i++)
        if (exts[i]->running && exts[i]->api->event) handled |= exts[i]->api->event(ev) != 0;
    return handled;
}

void extensions_emit_text(RidaEventType type, const char *text) {
    RidaEvent e;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.type = type;
    e.text = text;
    extensions_emit(&e);
}

/* ---- commands ---- */

int extension_commands(unsigned place, ExtCommand *out, int max) {
    int n = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; exts[i]->running && k < exts[i]->ncommands && n < max; k++)
            if (exts[i]->commands[k].places & place) {
                const Command *q = &exts[i]->commands[k];
                ExtCommand c = {q->title, q->icon, q->selected, i, k};
                out[n++] = c;
            }
    return n;
}

void extension_run(ExtCommand c) {
    if (c.ext < count && exts[c.ext]->running && c.index < exts[c.ext]->ncommands) {
        Command *k = &exts[c.ext]->commands[c.index];
        k->run(k->user);
    }
}

/* Letters that are being written are not shortcuts. */
static int written(int vk, int mods) { return ui_typing() && !(mods & (RIDA_MOD_CTRL | RIDA_MOD_ALT)) && !(vk >= VK_F1 && vk <= VK_F24); }

void extension_shortcuts(void) {
    for (int i = 0; i < count; i++)
        for (int k = 0; exts[i]->running && k < exts[i]->ncommands; k++) {
            Command *c = &exts[i]->commands[k];
            if (c->key && !written(c->key, c->mods) && ui_key(c->key, c->mods)) {
                c->run(c->user);
                return; /* it may have changed the list */
            }
        }
    for (int i = 0; i < ui.nkeys; i++) {
        if (!ui.keys[i].vk || written(ui.keys[i].vk, ui.keys[i].mods)) continue;
        RidaEvent e;
        memset(&e, 0, sizeof(e));
        e.struct_size = sizeof(e);
        e.type = RIDA_EVENT_KEY;
        e.key = ui.keys[i].vk;
        e.modifiers = ui.keys[i].mods;
        if (extensions_emit(&e)) ui.keys[i].vk = 0;
    }
}

/* ---- views ---- */

int extension_views(RidaViewPlace place, ExtView *out, int max) {
    int n = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; exts[i]->running && k < exts[i]->nviews && n < max; k++) {
            const View *v = &exts[i]->views[k];
            if (v->place != place) continue;
            ExtView o = {v->title, v->icon, v->key, i, k};
            out[n++] = o;
        }
    return n;
}

void extension_view_draw(ExtView o, R r) {
    if (o.ext >= count || o.index >= exts[o.ext]->nviews) return;
    View *v = &exts[o.ext]->views[o.index];
    u32 id = ui_id(v->key, 0);
    UiScroll s = v->scroll;
    ui_scroll_begin(id, r, &s);
    float h = ext_ui_run(id, r_make(r.x + 16, r.y + 16 - s.y, r.w - 32, K_MAX(r.h - 32, 0)), theme.raised, v->build, v->user);
    ui_scroll_end(id, r, &s, h + 32);
    /* build() may have removed the view */
    if (o.index < exts[o.ext]->nviews) exts[o.ext]->views[o.index].scroll = s;
}

float extension_settings_draw(const char *id, R r) {
    Ext *e = find(id);
    float h = 0;
    for (int k = 0; e && e->running && k < e->nviews; k++)
        if (e->views[k].place == RIDA_VIEW_SETTINGS)
            h += ext_ui_run(ui_id(e->views[k].key, 1), r_make(r.x, r.y + h, r.w, 0), theme.raised, e->views[k].build, e->views[k].user);
    return h;
}

float extension_float_draw(ExtView o, R r, float scroll) {
    if (o.ext >= count || o.index >= exts[o.ext]->nviews) return 0;
    View *v = &exts[o.ext]->views[o.index];
    return ext_ui_run(ui_id(v->key, 2), r_make(r.x, r.y - scroll, r.w, r.h), theme.surface, v->build, v->user);
}

ExtFloat *extension_float(ExtView o) { return o.ext < count && o.index < exts[o.ext]->nviews ? &exts[o.ext]->views[o.index].floating : NULL; }

void extension_float_closed(ExtView o) {
    RidaEvent e;
    if (o.ext >= count || o.index >= exts[o.ext]->nviews || !exts[o.ext]->api->event) return;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.type = RIDA_EVENT_VIEW_CLOSED;
    e.text = exts[o.ext]->views[o.index].id;
    exts[o.ext]->api->event(&e);
}

/* ---- layers ---- */

int extension_layers(ExtLayer *out, int max) {
    int n = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; exts[i]->running && k < exts[i]->nlayers && n < max; k++) {
            const Layer *l = &exts[i]->layers[k];
            ExtLayer o = {l->key, l->draw, l->pointer, l->user};
            out[n++] = o;
        }
    return n;
}
