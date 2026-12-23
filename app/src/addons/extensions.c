#include "addons/extensions.h"

#include "addons/addons.h"
#include "addons/ext_ui.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "platform/shell.h"
#include "views/reader.h"

#include <stdio.h>

typedef struct Command {
    char *id, *title;
    unsigned places;
    int key, mods;
    void (*run)(void *);
    void *user;
} Command;

typedef struct View {
    char *id, *title, *icon, *key;
    RidaViewPlace place;
    void (*build)(void *, const RidaUi *);
    void *user;
    UiScroll scroll;
} View;

typedef struct Ext {
    char id[64];
    int running;
    const RidaExtension *api;
    RidaApp app;
    Command commands[32];
    int ncommands;
    View views[16];
    int nviews;
} Ext;

/* Pointers, because each RidaApp lives inside and must never move. */
static Ext *exts[64];
static int count;
static char requested[160];

/* ---- functions offered to extensions ---- */

static void app_log_(void *c, const char *s) { app_log("%s: %s", ((Ext *)c)->id, s ? s : ""); }
static void app_notify(void *c, const char *s) { (void)c, ui_toast(s ? s : ""); }

static void app_remove_command(void *c, const char *id) {
    Ext *e = c;
    for (int i = 0; i < e->ncommands; i++) {
        if (strcmp(e->commands[i].id, id)) continue;
        k_free(e->commands[i].id);
        k_free(e->commands[i].title);
        memmove(&e->commands[i], &e->commands[i + 1], (size_t)(--e->ncommands - i) * sizeof(Command));
        return;
    }
}

static void app_add_command(void *c, const RidaCommand *d) {
    Ext *e = c;
    if (!d || !d->id || !d->run) return;
    app_remove_command(c, d->id);
    if (e->ncommands == K_COUNT(e->commands)) return;
    Command *k = &e->commands[e->ncommands++];
    k->id = k_strdup(d->id);
    k->title = k_strdup(d->title ? d->title : d->id);
    k->places = d->places;
    k->key = d->key;
    k->mods = d->modifiers;
    k->run = d->run;
    k->user = d->user;
}

static void app_post(void *c, void (*fn)(void *), void *user) { (void)c, ui_post(fn, user); }

static void app_run_async(void *c, void (*work)(void *), void (*done)(void *), void *user) {
    (void)c;
    if (work) job_run(JOB_SOON, work, done, user);
}

static int app_document_open(void *c, const wchar_t *path) {
    (void)c;
    if (!path) return 0;
    reader_open(path);
    return 1;
}
static const wchar_t *app_document_path(void *c) { return (void)c, reader_path(); }
static int app_page_current(void *c) { return (void)c, reader_page(); }
static int app_page_count(void *c) { return (void)c, reader_page_count(); }
static void app_page_go(void *c, int page) { (void)c, reader_go(page, 0); }

static int copy_out(char *text, char *buf, int size) {
    int n = text ? (int)strlen(text) : 0;
    if (buf && size > 0) k_strlcpy(buf, text ? text : "", (size_t)size);
    k_free(text);
    return n;
}
static int app_selection_text(void *c, char *b, int n) { return (void)c, copy_out(reader_selection(), b, n); }
static int app_page_text(void *c, int page, char *b, int n) { return (void)c, copy_out(reader_page_text(page), b, n); }
static const char *app_language(void *c) { return (void)c, i18n_language(); }
static int app_theme_color(void *c, const char *name, uint32_t *v) { return (void)c, name && v && theme_color(name, v); }
static void app_clipboard(void *c, const char *s) { (void)c, clipboard_set(s ? s : ""); }

static int app_setting_get(void *c, const char *key, char *buf, int size) {
    char k[256];
    snprintf(k, sizeof(k), "ext.%s.%s", ((Ext *)c)->id, key);
    const char *v = setting(k, NULL);
    if (!v) return -1;
    if (buf && size > 0) k_strlcpy(buf, v, (size_t)size);
    return (int)strlen(v);
}
static void app_setting_set(void *c, const char *key, const char *value) {
    char k[256];
    snprintf(k, sizeof(k), "ext.%s.%s", ((Ext *)c)->id, key);
    setting_set(k, value);
}

static void app_remove_view(void *c, const char *id) {
    Ext *e = c;
    for (int i = 0; i < e->nviews; i++) {
        View *v = &e->views[i];
        if (strcmp(v->id, id)) continue;
        k_free(v->id), k_free(v->title), k_free(v->icon), k_free(v->key);
        memmove(v, v + 1, (size_t)(--e->nviews - i) * sizeof(View));
        return;
    }
}

static void app_add_view(void *c, const RidaView *d) {
    Ext *e = c;
    if (!d || !d->id || !d->build) return;
    app_remove_view(c, d->id);
    if (e->nviews == K_COUNT(e->views)) return;
    View *v = &e->views[e->nviews++];
    char key[160];
    memset(v, 0, sizeof(*v));
    snprintf(key, sizeof(key), "%s/%s", e->id, d->id);
    v->id = k_strdup(d->id);
    v->title = k_strdup(d->title ? d->title : d->id);
    v->icon = d->icon ? k_strdup(d->icon) : NULL;
    v->key = k_strdup(key);
    v->place = d->place;
    v->build = d->build;
    v->user = d->user;
}

static void app_show_view(void *c, const char *id) {
    snprintf(requested, sizeof(requested), "%s/%s", ((Ext *)c)->id, id ? id : "");
    ui_redraw();
}
static void app_redraw(void *c) { (void)c, ui_redraw(); }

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
        RidaApp app = {RIDA_EXTENSION_ABI, sizeof(RidaApp), e, app_log_, app_notify, app_add_command, app_remove_command,
                       app_post, app_run_async, app_document_open, app_document_path, app_page_current, app_page_count,
                       app_page_go, app_selection_text, app_page_text, app_language, app_theme_color, app_clipboard,
                       app_setting_get, app_setting_set, app_add_view, app_remove_view, app_show_view, app_redraw};
        e->app = app;
        e->api = x;
        ok = x->load(&e->app);
    }
    e->running = ok;
    app_log("extension %s: %s", id, ok ? "running" : "failed");
    if (!ok) {
        char text[200];
        while (e->ncommands) app_remove_command(e, e->commands[0].id);
        while (e->nviews) app_remove_view(e, e->views[0].id);
        ui_toast(tr_fill(text, sizeof(text), T(EXTENSION_FAILED), a->name, NULL));
    }
}

/* The DLL stays in memory: it may own threads or pending async work. */
void extension_stop(const char *id) {
    Ext *e = find(id);
    if (!e || !e->running) return;
    e->running = 0;
    if (e->api->unload) e->api->unload();
    while (e->ncommands) app_remove_command(e, e->commands[0].id);
    while (e->nviews) app_remove_view(e, e->views[0].id);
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
                ExtCommand c = {exts[i]->commands[k].title, i, k};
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

void extension_shortcuts(void) {
    for (int i = 0; i < count; i++)
        for (int k = 0; exts[i]->running && k < exts[i]->ncommands; k++) {
            Command *c = &exts[i]->commands[k];
            if (c->key && ui_key(c->key, c->mods)) {
                c->run(c->user);
                return; /* it may have changed the list */
            }
        }
    for (int i = 0; i < ui.nkeys; i++) {
        if (!ui.keys[i].vk) continue;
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

const char *extension_requested_view(void) {
    static char now[160];
    if (!requested[0]) return NULL;
    memcpy(now, requested, sizeof(now));
    requested[0] = 0;
    return now;
}

void extension_view_draw(ExtView o, R r) {
    if (o.ext >= count || o.index >= exts[o.ext]->nviews) return;
    View *v = &exts[o.ext]->views[o.index];
    u32 id = ui_id(v->key, 0);
    UiScroll s = v->scroll;
    ui_scroll_begin(id, r, &s);
    float h = ext_ui_run(id, r_make(r.x + 16, r.y + 16 - s.y, r.w - 32, 0), v->build, v->user);
    ui_scroll_end(id, r, &s, h + 32);
    /* build() may have removed the view */
    if (o.index < exts[o.ext]->nviews) exts[o.ext]->views[o.index].scroll = s;
}

float extension_settings_draw(const char *id, R r) {
    Ext *e = find(id);
    float h = 0;
    for (int k = 0; e && e->running && k < e->nviews; k++)
        if (e->views[k].place == RIDA_VIEW_SETTINGS)
            h += ext_ui_run(ui_id(e->views[k].key, 1), r_make(r.x, r.y + h, r.w, 0), e->views[k].build, e->views[k].user);
    return h;
}
