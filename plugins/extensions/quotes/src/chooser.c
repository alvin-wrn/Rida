/* Beside the selected text: which lists to put it in. */
#include "quotes.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define I_PLUS "M12 5.500v13M5.500 12h13"

static Quote draft;  /* the selection, until a list is chosen */
static u32 chosen;   /* and then the quote */
static char name[NAME_SIZE];
static int fresh;

static char *info(const char *key) {
    char s[600] = "";
    app->document_info(app->ctx, key, s, sizeof(s));
    return k_strdup(s);
}

/* Takes the selection. The same passage again is the same quote. */
static int take(void) {
    const wchar_t *p = app->document_path(app->ctx);
    int n = app->selection_text(app->ctx, NULL, 0);
    char where[32] = "";
    quote_free(&draft);
    memset(&draft, 0, sizeof(draft));
    chosen = 0;
    if (!p || n < 1) {
        app->notify(app->ctx, tr("Select the text to quote first", "Selecciona antes el texto que quieres citar"));
        return 0;
    }
    draft.text = k_alloc((size_t)n + 1);
    app->selection_text(app->ctx, draft.text, n + 1);
    for (char *c = draft.text; *c; c++)
        if ((u8)*c < ' ') *c = ' ';
    draft.path = k_wide_to_utf8(p);
    RidaAnchor page = {app->page_current(app->ctx), -1, -1, 0, 0, 0};
    if (!app->selection_anchor(app->ctx, &draft.at, NULL)) draft.at = page;
    app->place_label(app->ctx, &draft.at, where, sizeof(where));
    draft.where = k_strdup(where);
    draft.doc = info("title");
    draft.author = info("author");
    draft.comment = k_strdup("");
    for (int i = 0; i < count; i++)
        if (!quotes[i].gone && quotes[i].at.page == draft.at.page && !strcmp(quotes[i].path, draft.path) && !strcmp(quotes[i].text, draft.text)) chosen = quotes[i].id;
    return 1;
}

static Quote *keep(void) {
    Quote *q = quote_find(chosen);
    FILETIME f;
    if (q && !q->gone) return q;
    q = quote_new();
    u32 id = q->id;
    *q = draft;
    memset(&draft, 0, sizeof(draft));
    GetSystemTimeAsFileTime(&f);
    q->id = chosen = id;
    q->match = 1;
    q->made = (double)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000 - 11644473600ull);
    store_changed();
    return q;
}

void chooser_open(void) {
    const RidaFloating f = {sizeof(f), RIDA_FLOAT_SELECTION, 0, 0, 0, 300, 0};
    if (!take()) return;
    name[0] = 0;
    fresh = 1;
    app->show_floating(app->ctx, "chooser", &f);
}

void chooser_closed(void) {
    quote_free(&draft);
    chosen = 0;
}

void add_to_last(void) {
    char s[200];
    List *l = app->setting_get(app->ctx, "last", s, sizeof(s)) > 0 ? list_find((u32)strtoul(s, NULL, 10)) : NULL;
    if (!l || l->gone) {
        chooser_open(); /* there is no last one yet */
        return;
    }
    if (!take()) return;
    put_in(keep(), l->id, 1);
    snprintf(s, sizeof(s), tr("Added to %.100s", "A\xC3\xB1" "adida a %.100s"), l->name);
    app->notify(app->ctx, s);
    chooser_closed();
}

static int contains(const char *text, const char *what) {
    wchar_t *a = k_utf8_to_wide(text), *b = k_utf8_to_wide(what);
    int at = FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, a, -1, b, -1, NULL, NULL, NULL, 0);
    k_free(a);
    k_free(b);
    return at >= 0;
}

static void view(void *user, const RidaUi *ui) {
    static const float wide[] = {0, 36};
    const char *hint = tr("New list, or search", "Lista nueva, o buscar");
    char s[NAME_SIZE], label[NAME_SIZE + 20], detail[32];
    void *c = ui->ctx;
    int live = 0, shown = 0;
    (void)user;
    for (int i = 0; i < nlists; i++) live += !lists[i].gone;
    ui->row_begin(c, wide, 2);
    if (fresh) ui->focus(c, hint), fresh = 0;
    ui->text_field(c, hint, name, sizeof(name));
    int add = ui->icon_button(c, "add", I_PLUS, tr("Create this list and add the quote", "Crear esta lista y a\xC3\xB1" "adir la cita"), 0);
    ui->row_end(c);
    add |= ui->key(c, VK_RETURN, 0);
    if (add && name[strspn(name, " ")]) {
        put_in(keep(), list_named(name + strspn(name, " "))->id, 1);
        name[0] = 0;
    }
    if (live > 6) ui->scroll_begin(c, "lists", 280);
    const Quote *q = quote_find(chosen);
    for (int i = 0; i < nlists; i++) {
        const List *l = &lists[i];
        if (l->gone || (*name && !contains(l->name, name))) continue;
        int in = q && in_list(q, l->id);
        one_line(s, sizeof(s), l->name);
        snprintf(label, sizeof(label), "%s##%u", s, l->id);
        snprintf(detail, sizeof(detail), list_size(l->id) == 1 ? tr("1 quote", "1 cita") : tr("%d quotes", "%d citas"), list_size(l->id));
        if (ui->list_item(c, label, detail, in)) {
            put_in(keep(), l->id, !in);
            q = quote_find(chosen);
        }
        shown++;
    }
    if (live > 6) ui->scroll_end(c);
    ui->space(c, 6);
    if (!live) ui->muted(c, tr("Write a name for your first list and press Enter.", "Escribe un nombre para tu primera lista y pulsa Intro."));
    else if (!shown) ui->muted(c, tr("Press Enter to create it.", "Pulsa Intro para crearla."));
    else if (!q) ui->muted(c, tr("Choose where to keep this quote.", "Elige d\xC3\xB3nde guardar esta cita."));
}

void chooser_add_view(void) {
    const RidaView v = {"chooser", "", RIDA_VIEW_FLOATING, NULL, view, NULL};
    app->add_view(app->ctx, &v);
}
