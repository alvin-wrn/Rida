/*
 * Quotes: passages kept in lists of your own, across all documents.
 *
 *     quotes.c    what lists and quotes do, deleting and undoing, events
 *     store.c     quotes.json
 *     chooser.c   the panel to choose a list for the selected text
 *     page.c      the library of quotes
 *     export.c    Markdown
 */
#include "quotes.h"

#include <stdio.h>

#define I_QUOTE "M10.500 6.500C7 7.500 5 10 5 13.500v3A1.500 1.500 0 0 0 6.500 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14A1.500 1.500 0 0 0 9 12.500H5.200M19 6.500c-3.500 1-5.500 3.500-5.500 7v3A1.500 1.500 0 0 0 15 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14a1.500 1.500 0 0 0-1.500-1.500h-3.800"

const RidaApp *app;

const char *tr(const char *en, const char *es) { return strcmp(app->language(app->ctx), "es") ? en : es; }

void set_text(char **field, const char *value) {
    char *s = k_strdup(value);
    k_free(*field);
    *field = s;
}

/* ---- lists ---- */

List *list_named(const char *name) {
    for (int i = 0; i < nlists; i++)
        if (!lists[i].gone && !k_stricmp(lists[i].name, name)) return &lists[i];
    store_changed();
    return list_new(0, name);
}

int in_list(const Quote *q, u32 id) {
    for (int i = 0; i < q->n; i++)
        if (q->in[i] == id) return 1;
    return 0;
}

int unsorted(const Quote *q) {
    for (int i = 0; i < q->n; i++) {
        const List *l = list_find(q->in[i]);
        if (l && !l->gone) return 0;
    }
    return 1;
}

int list_size(u32 id) {
    int n = 0;
    for (int i = 0; i < count; i++) n += !quotes[i].gone && in_list(&quotes[i], id);
    return n;
}

void put_in(Quote *q, u32 list, int on) {
    char s[16];
    if (on == in_list(q, list)) return;
    if (on) {
        K_PUSH(q->in, q->n, q->cap, list);
        snprintf(s, sizeof(s), "%u", list);
        app->setting_set(app->ctx, "last", s);
    } else {
        int k = 0;
        for (int i = 0; i < q->n; i++)
            if (q->in[i] != list) q->in[k++] = q->in[i];
        q->n = k;
    }
    store_changed();
}

void quote_go(const Quote *q) {
    wchar_t *w = k_utf8_to_wide(q->path);
    app->document_open_at(app->ctx, w, &q->at);
    k_free(w);
}

/* ---- deleting ---- */

typedef struct Removed { int list; u32 id; } Removed;
static Removed removed[100];
static int nremoved;

static void remember(int list, u32 id) {
    const Removed x = {list, id};
    if (nremoved == K_COUNT(removed)) memmove(removed, removed + 1, sizeof(Removed) * (size_t)--nremoved);
    removed[nremoved++] = x;
    store_changed();
}

void remove_quote(u32 id) {
    Quote *q = quote_find(id);
    if (q) q->gone = 1, remember(0, id);
}

void remove_list(u32 id) {
    List *l = list_find(id);
    if (l) l->gone = 1, remember(1, id);
}

int removed_what(char *out, size_t size) {
    if (!nremoved) return 0;
    const Removed *x = &removed[nremoved - 1];
    const List *l = x->list ? list_find(x->id) : NULL;
    if (l) snprintf(out, size, tr("List deleted: %.60s. Its quotes were kept", "Lista eliminada: %.60s. Sus citas se conservan"), l->name);
    else k_strlcpy(out, tr("Quote deleted", "Cita eliminada"), size);
    return 1;
}

void removed_undo(void) {
    if (!nremoved) return;
    const Removed x = removed[--nremoved];
    List *l = x.list ? list_find(x.id) : NULL;
    Quote *q = x.list ? NULL : quote_find(x.id);
    if (l) l->gone = 0;
    if (q) q->gone = 0;
    store_changed();
}

/* ---- life ---- */

static void choose(void *user) { (void)user, chooser_open(); }
static void again(void *user) { (void)user, add_to_last(); }

static void add_everything(void) {
    const RidaCommand c[] = {
        {"choose", tr("Add to a list of quotes", "A\xC3\xB1" "adir a una lista de citas"), RIDA_PLACE_SELECTION, 'Q', RIDA_MOD_CTRL, choose, NULL},
        {"again", "", 0, 'Q', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, again, NULL},
    };
    for (int i = 0; i < K_COUNT(c); i++) app->add_command(app->ctx, &c[i]);
    app->set_command_icon(app->ctx, "choose", I_QUOTE);
    chooser_add_view();
    page_add_view();
}

static int load(const RidaApp *a) {
    if (!RIDA_HAS(a, data_dir)) {
        a->notify(a->ctx, "Quotes needs a newer version of the reader");
        return 0;
    }
    app = a;
    store_load();
    add_everything();
    return 1;
}

static void unload(void) {
    chooser_closed();
    page_closed();
    store_flush();
    for (int i = 0; i < count; i++) quote_free(&quotes[i]);
    for (int i = 0; i < nlists; i++) k_free(lists[i].name);
    count = nlists = nremoved = 0;
}

static int event(const RidaEvent *e) {
    switch (e->type) {
    case RIDA_EVENT_DOCUMENT_MOVED: {
        char *to = k_wide_to_utf8(e->path);
        for (int i = 0; i < count; i++)
            if (!strcmp(quotes[i].path, e->text)) set_text(&quotes[i].path, to), store_changed();
        k_free(to);
        break;
    }
    case RIDA_EVENT_VIEW_CLOSED: chooser_closed(); break;
    case RIDA_EVENT_APP_CLOSING: store_flush(); break;
    case RIDA_EVENT_LANGUAGE_CHANGED: add_everything(); break;
    default: break;
    }
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t host_abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "quotes", "1.0.0", load, unload, event};
    return host_abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
