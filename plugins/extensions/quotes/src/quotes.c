/*
 * Quotes: passages kept in lists of your own, across all documents.
 *
 *     quotes.c    what lists and quotes do, the trash, events
 *     store.c     quotes.json
 *     chooser.c   the panel to choose a list for the selected text
 *     page.c      the library of quotes
 *     export.c    Markdown
 */
#include "quotes.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define I_QUOTE "M10.500 6.500C7 7.500 5 10 5 13.500v3A1.500 1.500 0 0 0 6.500 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14A1.500 1.500 0 0 0 9 12.500H5.200M19 6.500c-3.500 1-5.500 3.500-5.500 7v3A1.500 1.500 0 0 0 15 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14a1.500 1.500 0 0 0-1.500-1.500h-3.800"

const RidaApp *app;
int trash_days = 30;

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

static double now(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (double)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000 - 11644473600ull);
}

void remove_quote(u32 id) {
    Quote *q = quote_find(id);
    if (!q) return;
    q->gone = now();
    store_changed();
    app->notify(app->ctx, tr("Quote moved to the trash of the quotes", "Cita movida a la papelera de las citas"));
}

void remove_list(u32 id) {
    List *l = list_find(id);
    if (!l) return;
    l->gone = now();
    store_changed();
    app->notify(app->ctx, tr("List moved to the trash of the quotes. Its quotes were kept", "Lista movida a la papelera de las citas. Sus citas se conservan"));
}

static void quote_out(int i) {
    quote_free(&quotes[i]);
    memmove(&quotes[i], &quotes[i + 1], (size_t)(--count - i) * sizeof(*quotes));
    store_changed();
}

static void list_out(int i) {
    u32 id = lists[i].id;
    for (int k = 0; k < count; k++) {
        Quote *q = &quotes[k];
        int n = 0;
        for (int j = 0; j < q->n; j++)
            if (q->in[j] != id) q->in[n++] = q->in[j];
        q->n = n;
    }
    k_free(lists[i].name);
    memmove(&lists[i], &lists[i + 1], (size_t)(--nlists - i) * sizeof(*lists));
    store_changed();
}

void erase_quote(u32 id) {
    for (int i = count - 1; i >= 0; i--)
        if (quotes[i].id == id && quotes[i].gone) quote_out(i);
}

void erase_list(u32 id) {
    for (int i = nlists - 1; i >= 0; i--)
        if (lists[i].id == id && lists[i].gone) list_out(i);
}

int trash_count(void) {
    int n = 0;
    for (int i = 0; i < count; i++) n += quotes[i].gone > 0;
    for (int i = 0; i < nlists; i++) n += lists[i].gone > 0;
    return n;
}

static void older_than(double limit) {
    for (int i = count - 1; i >= 0; i--)
        if (quotes[i].gone && quotes[i].gone <= limit) quote_out(i);
    for (int i = nlists - 1; i >= 0; i--)
        if (lists[i].gone && lists[i].gone <= limit) list_out(i);
}

void trash_empty(void) { older_than(1e300); }

void trash_expire(void) {
    if (trash_days) older_than(now() - 86400.0 * trash_days);
}

static void every_hour(void *user) {
    trash_expire();
    app->post_later(app->ctx, 3600000, every_hour, user);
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
    char s[8];
    if (!RIDA_HAS(a, data_dir)) {
        a->notify(a->ctx, "Quotes needs a newer version of the reader");
        return 0;
    }
    app = a;
    if (app->setting_get(app->ctx, "trash_days", s, sizeof(s)) > 0) trash_days = K_CLAMP(atoi(s), 0, 3650);
    store_load();
    every_hour(NULL);
    add_everything();
    return 1;
}

static void unload(void) {
    chooser_closed();
    page_closed();
    store_flush();
    for (int i = 0; i < count; i++) quote_free(&quotes[i]);
    for (int i = 0; i < nlists; i++) k_free(lists[i].name);
    count = nlists = 0;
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
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "quotes", "1.1.0", load, unload, event};
    return host_abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
