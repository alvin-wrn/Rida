/* The functions offered to extensions. */
#include "addons/ext_state.h"
#include "addons/guard.h"

#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "platform/shell.h"
#include "views/reader.h"
#include "views/reader_layers.h"
#include "views/views.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static char requested[160];

static void app_log_(void *c, const char *s) { app_log("%s: %s", ((Ext *)c)->id, s ? s : ""); }
static void app_notify(void *c, const char *s) { (void)c, ui_toast(s ? s : ""); }

static Command *command(Ext *e, const char *id) {
    for (int i = 0; i < e->ncommands; i++)
        if (id && !strcmp(e->commands[i].id, id)) return &e->commands[i];
    return NULL;
}

static void app_remove_command(void *c, const char *id) {
    Ext *e = c;
    for (int i = 0; i < e->ncommands; i++) {
        if (strcmp(e->commands[i].id, id)) continue;
        k_free(e->commands[i].id);
        k_free(e->commands[i].title);
        k_free(e->commands[i].icon);
        memmove(&e->commands[i], &e->commands[i + 1], (size_t)(--e->ncommands - i) * sizeof(Command));
        return;
    }
}

static void app_add_command(void *c, const RidaCommand *d) {
    Ext *e = c;
    if (!d || !d->id || !d->run) return;
    Command *k = command(e, d->id); /* one that is replaced keeps its place, icon and state */
    if (!k) {
        if (e->ncommands == K_COUNT(e->commands)) return;
        k = &e->commands[e->ncommands++];
        memset(k, 0, sizeof(*k));
        k->id = k_strdup(d->id);
    }
    char *title = k_strdup(d->title ? d->title : d->id);
    k_free(k->title);
    k->title = title;
    k->places = d->places;
    k->key = d->key;
    k->mods = d->modifiers;
    k->run = d->run;
    k->user = d->user;
}

static void app_command_icon(void *c, const char *id, const char *svg) {
    Command *k = command(c, id);
    char *icon = svg ? k_strdup(svg) : NULL;
    if (!k) {
        k_free(icon);
        return;
    }
    k_free(k->icon);
    k->icon = icon;
}

static void app_command_state(void *c, const char *id, int selected) {
    Command *k = command(c, id);
    if (k) k->selected = selected != 0, ui_redraw();
}

/* Functions of an extension that wait for their turn. */
typedef struct Call {
    Ext *e;
    void (*work)(void *), (*fn)(void *);
    void *user;
} Call;

static void call_now(void *arg) {
    Call *q = arg;
    GuardCall g = guard_enter(q->e->id);
    if (q->fn) q->fn(q->user);
    guard_leave(g);
    k_free(q);
}

static void call_work(void *arg) {
    Call *q = arg;
    q->work(q->user);
}

static Call *call_new(void *c, void (*work)(void *), void (*fn)(void *), void *user) {
    Call *q = k_alloc(sizeof(*q));
    q->e = c, q->work = work, q->fn = fn, q->user = user;
    return q;
}

static void app_post(void *c, void (*fn)(void *), void *user) {
    if (fn) ui_post(call_now, call_new(c, NULL, fn, user));
}

static void app_run_async(void *c, void (*work)(void *), void (*done)(void *), void *user) {
    if (work) job_run(JOB_SOON, call_work, call_now, call_new(c, work, done, user));
}
static int app_document_open(void *c, const wchar_t *path) {
    (void)c;
    if (!path) return 0;
    app_open_document(path);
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

/* ---- views ---- */

static View *view(Ext *e, const char *id) {
    for (int i = 0; i < e->nviews; i++)
        if (id && !strcmp(e->views[i].id, id)) return &e->views[i];
    return NULL;
}

static void app_remove_view(void *c, const char *id) {
    Ext *e = c;
    View *v = view(e, id);
    if (!v) return;
    k_free(v->id), k_free(v->title), k_free(v->icon), k_free(v->key);
    memmove(v, v + 1, (size_t)(&e->views[--e->nviews] - v) * sizeof(View));
}

static void app_add_view(void *c, const RidaView *d) {
    Ext *e = c;
    if (!d || !d->id || !d->build) return;
    View *v = view(e, d->id), old;
    memset(&old, 0, sizeof(old));
    if (v) { /* replaced: where it was, and as scrolled as it was */
        old = *v;
        k_free(v->id), k_free(v->title), k_free(v->icon), k_free(v->key);
    } else {
        if (e->nviews == K_COUNT(e->views)) return;
        v = &e->views[e->nviews++];
    }
    char key[160];
    memset(v, 0, sizeof(*v));
    v->scroll = old.scroll;
    v->floating = old.floating;
    snprintf(key, sizeof(key), "%s/%s", e->id, d->id);
    v->id = k_strdup(d->id);
    v->title = k_strdup(d->title ? d->title : d->id);
    v->icon = d->icon ? k_strdup(d->icon) : NULL;
    v->key = k_strdup(key);
    v->place = d->place;
    v->build = d->build;
    v->user = d->user;
}

static void app_show_floating(void *c, const char *id, const RidaFloating *how) {
    static u32 order;
    View *v = view(c, id);
    if (!v || v->place != RIDA_VIEW_FLOATING) return;
    ExtFloat *f = &v->floating;
    memset(&f->how, 0, sizeof(f->how));
    if (how) memcpy(&f->how, how, K_MIN(sizeof(f->how), (size_t)how->struct_size));
    f->shown = 1;
    f->placed = 0;
    f->order = ++order;
    v->scroll.y = v->scroll.target = 0;
    ui_redraw();
}

static void app_hide_view(void *c, const char *id) {
    View *v = view(c, id);
    if (v) v->floating.shown = 0, ui_redraw();
}

static void app_show_view(void *c, const char *id) {
    View *v = view(c, id);
    if (v && v->place == RIDA_VIEW_FLOATING) {
        app_show_floating(c, id, NULL);
        return;
    }
    snprintf(requested, sizeof(requested), "%s/%s", ((Ext *)c)->id, id ? id : "");
    ui_redraw();
}
static void app_redraw(void *c) { (void)c, ui_redraw(); }

const char *extension_requested_view(void) {
    static char now[160];
    if (!requested[0]) return NULL;
    memcpy(now, requested, sizeof(now));
    requested[0] = 0;
    return now;
}

/* ---- layers ---- */

static void app_remove_layer(void *c, const char *id) {
    Ext *e = c;
    for (int i = 0; i < e->nlayers; i++) {
        Layer *l = &e->layers[i];
        if (!id || strcmp(l->id, id)) continue;
        reader_layer_removed(l->key);
        k_free(l->id), k_free(l->key);
        memmove(l, l + 1, (size_t)(--e->nlayers - i) * sizeof(Layer));
        return;
    }
}

static void app_add_layer(void *c, const RidaLayer *d) {
    Ext *e = c;
    char key[160];
    if (!d || !d->id || !d->draw) return;
    app_remove_layer(c, d->id);
    if (e->nlayers == K_COUNT(e->layers)) return;
    snprintf(key, sizeof(key), "%s/%s", e->id, d->id);
    Layer l = {k_strdup(d->id), k_strdup(key), d->draw, d->pointer, d->user};
    e->layers[e->nlayers++] = l;
    ui_redraw();
}

static void app_capture(void *c, const char *id, int on) {
    Ext *e = c;
    for (int i = 0; i < e->nlayers; i++)
        if (id && !strcmp(e->layers[i].id, id)) reader_layer_capture(e->layers[i].key, on);
}

/* ---- places ---- */

static int app_anchor_make(void *c, int page, float x, float y, RidaAnchor *out) { return (void)c, out && reader_anchor_make(page, x, y, out); }
static int app_anchor_page(void *c, const RidaAnchor *a) { return (void)c, a ? reader_anchor_page(a) : -1; }
static int app_anchor_find(void *c, RidaAnchor *a, RidaPlace *out) { return (void)c, a && out && reader_anchor_find(a, out); }
static int app_selection_anchor(void *c, RidaAnchor *a, RidaAnchor *b) { return (void)c, a && reader_anchor_selection(a, b); }

static int app_view_anchor(void *c, RidaAnchor *out) { return (void)c, out && reader_anchor_view(out); }

static int app_place_label(void *c, const RidaAnchor *a, char *buf, int size) {
    char s[32] = "";
    (void)c;
    if (a) reader_anchor_label(a, s, sizeof(s));
    return copy_out(k_strdup(s), buf, size);
}

static int app_document_open_at(void *c, const wchar_t *path, const RidaAnchor *at) {
    (void)c;
    if (!path || !at) return 0;
    reader_anchor_visit(path, at);
    if (reader_path() && !_wcsicmp(reader_path(), path)) app_go(VIEW_READER);
    else app_open_document(path);
    return 1;
}

/* ---- the rest ---- */

static int app_document_info(void *c, const char *key, char *buf, int size) {
    char s[600] = "";
    (void)c;
    if (key) reader_info(key, s, sizeof(s));
    return copy_out(k_strdup(s), buf, size);
}

/* Not a timer of the window: those wait until there is nothing to paint, which
 * is never while a caret blinks. */
typedef struct Later { struct Later *next; HANDLE timer; Ext *e; void (*fn)(void *); void *user; } Later;
static Later *laters;

static void later_now(void *arg) {
    Later *l = arg;
    for (Later **p = &laters; *p; p = &(*p)->next)
        if (*p == l) {
            *p = l->next;
            break;
        }
    (void)DeleteTimerQueueTimer(NULL, l->timer, NULL);
    GuardCall g = guard_enter(l->e->id);
    if (l->fn) l->fn(l->user);
    guard_leave(g);
    k_free(l);
    ui_redraw();
}

static VOID CALLBACK later_fired(PVOID arg, BOOLEAN timeout) { (void)timeout, ui_post(later_now, arg); }

static void app_post_later(void *c, int ms, void (*fn)(void *), void *user) {
    if (!fn) return;
    Later *l = k_alloc(sizeof(*l));
    l->e = c, l->fn = fn, l->user = user;
    l->next = laters;
    laters = l;
    if (!CreateTimerQueueTimer(&l->timer, NULL, later_fired, l, (DWORD)K_MAX(ms, 0), 0, WT_EXECUTEONLYONCE)) ui_post(later_now, l); /* better early than never */
}
static const wchar_t *app_data_dir(void *c) {
    Ext *e = c;
    if (!e->data) {
        char rel[96];
        snprintf(rel, sizeof(rel), "extensions/%s", e->id);
        e->data = path_join_utf8(path_data_dir(), rel);
    }
    path_make_dirs(e->data);
    return e->data;
}

void ext_api(Ext *e) {
    RidaApp app = {RIDA_EXTENSION_ABI, sizeof(RidaApp), e, app_log_, app_notify, app_add_command, app_remove_command,
                   app_post, app_run_async, app_document_open, app_document_path, app_page_current, app_page_count,
                   app_page_go, app_selection_text, app_page_text, app_language, app_theme_color, app_clipboard,
                   app_setting_get, app_setting_set, app_add_view, app_remove_view, app_show_view, app_redraw,
                   app_command_icon, app_command_state, app_show_floating, app_hide_view, app_add_layer, app_remove_layer,
                   app_capture, app_anchor_make, app_anchor_page, app_anchor_find, app_selection_anchor, app_view_anchor, app_place_label,
                   app_document_open_at, app_document_info, app_post_later, app_data_dir};
    e->app = app;
}

void ext_forget(Ext *e) {
    while (e->ncommands) app_remove_command(e, e->commands[0].id);
    while (e->nviews) app_remove_view(e, e->views[0].id);
    while (e->nlayers) app_remove_layer(e, e->layers[0].id);
    for (Later *l = laters; l; l = l->next)
        if (l->e == e) l->fn = NULL;
}