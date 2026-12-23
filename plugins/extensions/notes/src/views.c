/* The lists of notes: the side panel, for the open document, and the page. */
#include "notes.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define I_NOTE "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5M8.500 8.500h7M8.500 12h4.500"
#define I_ADD "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5M12 8v5M9.500 10.500h5"
#define I_BOOK "M12 6.500C10 5 7 4.500 3.500 4.700v13.600c3.500-.2 6.500.3 8.500 1.800 2-1.500 5-2 8.500-1.800V4.700C17 4.500 14 5 12 6.500zM12 6.500v13.600"
#define I_EDIT "M15.500 5l3.500 3.500L9 18.500l-4.500 1 1-4.500zM13 7.500l3.500 3.500"
#define I_TRASH "M5 7h14M10 7V4.500h4V7M7 7l.8 11.500a1.500 1.500 0 0 0 1.500 1.400h5.400a1.500 1.500 0 0 0 1.500-1.400L17 7"
#define I_COPY "M9.500 8.500h8A1.500 1.500 0 0 1 19 10v8a1.500 1.500 0 0 1-1.500 1.500h-8A1.500 1.500 0 0 1 8 18v-8a1.500 1.500 0 0 1 1.500-1.500zM5 15.500V6a1.500 1.500 0 0 1 1.500-1.500H14"
#define I_EXPORT "M12 15V4.500M7.500 8.500L12 4l4.500 4.500M5 14v4a1.500 1.500 0 0 0 1.500 1.500h11A1.500 1.500 0 0 0 19 18v-4"
#define I_CHECK "M5 12.500l4.500 4.500L19 7.500"
#define I_RESTORE "M4.500 9.500h10a5 5 0 0 1 0 10H9M8.500 5.500l-4 4 4 4"
#define DOT "  \xC2\xB7  "

const u32 palette[COLORS] = {0xFFE8B84A, 0xFF7DBB6A, 0xFF6BA6DC, 0xFFE07F9C, 0xFFB08AE0, 0xFFE58B4E};
int sorting, grouped = 1;

static char query[128];
static int only_color; /* 0 = all, or one more than its place in the palette */
static int stale = 1;  /* the search has to be done again */

/* ---- text ---- */

static void one_line(char *out, size_t size, const char *s) {
    k_strlcpy(out, s, size);
    if (strlen(s) >= size && size > 8) strcpy(out + strlen(out) - 4, "\xE2\x80\xA6");
    for (char *p = out; *p; p++)
        if ((u8)*p < ' ') *p = ' ';
    for (char *p = out; (p = strstr(p, "##")) != NULL;) *p = ' '; /* it means something in labels */
}

void note_name(const Note *n, char *out, size_t size) {
    const char *s = *n->title ? n->title : *n->comment ? n->comment : *n->quote ? n->quote
                  : n->scope == WHOLE ? tr("About the whole document", "Sobre todo el documento") : tr("About this page", "Sobre esta p\xC3\xA1gina");
    char t[90];
    one_line(t, sizeof(t), s);
    k_strlcpy(out, t, size);
}

void note_place(const Note *n, char *out, size_t size) {
    char place[64] = "", date[64] = "";
    if (n->scope == WHOLE) k_strlcpy(place, tr("Whole document", "Todo el documento"), sizeof(place));
    else if (strchr(n->where, '%')) k_strlcpy(place, n->where, sizeof(place));
    else if (*n->where) snprintf(place, sizeof(place), "%s %s", tr("Page", "P\xC3\xA1gina"), n->where);
    if (n->made > 0) {
        u64 t = ((u64)n->made + 11644473600ull) * 10000000;
        FILETIME f = {(DWORD)t, (DWORD)(t >> 32)};
        SYSTEMTIME utc, local;
        wchar_t w[40] = L"";
        FileTimeToSystemTime(&f, &utc);
        SystemTimeToTzSpecificLocalTime(NULL, &utc, &local);
        GetDateFormatEx(tr("", "es")[0] ? L"es-ES" : L"en-US", 0, &local, L"d MMM yyyy", w, K_COUNT(w), NULL);
        char *u = k_wide_to_utf8(w);
        k_strlcpy(date, u, sizeof(date));
        k_free(u);
    }
    snprintf(out, size, "%s%s%s", place, *place && *date ? DOT : "", date);
}

/* Beginning of a long text, for the card. */
static void excerpt(const RidaUi *ui, void (*how)(void *, const char *), const char *s, size_t most, const char *open, const char *close) {
    KBuf b = {0};
    char *cut = k_alloc(most + 1);
    k_strlcpy(cut, s, most + 1);
    k_buf_str(&b, open);
    k_buf_str(&b, cut);
    k_buf_str(&b, strlen(s) > most ? "\xE2\x80\xA6" : "");
    k_buf_str(&b, close);
    char *t = k_buf_cstr(&b);
    how(ui->ctx, t);
    k_free(t);
    k_free(cut);
}

/* ---- search and order ---- */

static int has(const char *text, const wchar_t *what) {
    wchar_t *w = k_utf8_to_wide(text);
    int at = FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, w, -1, what, -1, NULL, NULL, NULL, 0);
    k_free(w);
    return at >= 0;
}

static void search(void) {
    wchar_t *w = k_utf8_to_wide(query);
    for (int i = 0; i < count; i++) {
        Note *n = &notes[i];
        n->match = !*query || has(n->title, w) || has(n->comment, w) || has(n->quote, w) || has(n->doc, w) || has(n->author, w);
    }
    k_free(w);
    stale = 0;
}

static int cmp(const void *a, const void *b) {
    const Note *x = *(Note *const *)a, *y = *(Note *const *)b;
    int d = 0;
    if (sorting == 2) { /* as they come in the document */
        d = (y->scope == WHOLE) - (x->scope == WHOLE);
        if (!d) d = x->at.page - y->at.page;
        if (!d) d = x->at.index - y->at.index;
        if (!d) d = (x->at.dy > y->at.dy) - (x->at.dy < y->at.dy);
    }
    if (!d) d = (x->made < y->made) - (x->made > y->made);
    if (!d) d = (x->id < y->id) - (x->id > y->id);
    return sorting == 1 ? -d : d;
}

static int cmp_doc(const void *a, const void *b) {
    const Note *x = *(Note *const *)a, *y = *(Note *const *)b;
    int d = k_stricmp(x->doc, y->doc);
    if (!d) d = strcmp(x->path, y->path);
    return d ? d : cmp(a, b);
}

static Note **chosen(const char *path, int by_doc, int *n) {
    Note **v = k_alloc((size_t)(count + 1) * sizeof(Note *));
    *n = 0;
    if (stale || *query) search();
    for (int i = 0; i < count; i++) {
        Note *x = &notes[i];
        if (!x->gone && (x->match || edit_is(x, 0)) && (!path || !strcmp(x->path, path)) && (!only_color || x->color == only_color - 1)) v[(*n)++] = x;
    }
    qsort(v, (size_t)*n, sizeof(Note *), by_doc ? cmp_doc : cmp);
    return v;
}

/* ---- a note in a list ---- */

static void card(const RidaUi *ui, Note *n, int show_doc) {
    static const float narrow[] = {0, 32, 32}, wide[] = {0, 36, 36, 36};
    void *c = ui->ctx;
    char name[120], label[160], where[200], detail[400];
    int roomy = ui->width > 480, open = edit_is(n, 0), go, edit = 0, remove = 0;
    u32 id = n->id;
    note_place(n, where, sizeof(where));
    /* without a title it is known by its place: the text comes just below */
    if (*n->title || !*where) one_line(name, 90, *n->title ? n->title : tr("Note", "Nota"));
    else k_strlcpy(name, where, sizeof(name)), *where = 0;
    if (show_doc) snprintf(detail, sizeof(detail), "%.120s%s%s", n->doc, *where ? DOT : "", where);
    else k_strlcpy(detail, where, sizeof(detail));
    ui->group_begin(c);
    ui->group_color(c, palette[n->color]);
    ui->row_begin(c, roomy ? wide : narrow, roomy ? 4 : 3);
    snprintf(label, sizeof(label), "%s##go%u", name, id);
    go = ui->list_item(c, label, detail, 0);
    snprintf(label, sizeof(label), "edit%u", id);
    edit = ui->icon_button(c, label, open ? I_CHECK : I_EDIT, open ? tr("Done", "Hecho") : tr("Edit", "Editar"), 0);
    snprintf(label, sizeof(label), "copy%u", id);
    if (roomy && ui->icon_button(c, label, I_COPY, tr("Copy as Markdown", "Copiar como Markdown"), 0)) export_copy(n);
    snprintf(label, sizeof(label), "remove%u", id);
    remove = ui->icon_button(c, label, I_TRASH, tr("Delete", "Eliminar"), 0);
    ui->row_end(c);
    if (*n->quote) excerpt(ui, ui->muted, n->quote, open ? 4000 : 320, "\xE2\x80\x9C", "\xE2\x80\x9D");
    if (open) {
        edit_fields(ui, n, 0);
    } else if (*n->comment) {
        char *cut = k_strndup(n->comment, 2000);
        snprintf(label, sizeof(label), "text%u", id);
        edit |= ui->passage(c, label, cut, 6);
        k_free(cut);
    }
    ui->group_end(c);
    if (remove) note_remove(id);
    else if (edit) open ? edit_close() : edit_open(n, 0);
    else if (go) note_go(n);
}

static void problems(const RidaUi *ui) {
    void *c = ui->ctx;
    if (store_problem()) ui->text(c, store_problem());
    if (store_failing()) ui->text(c, tr("Your notes are not being saved: the folder of the extension cannot be used.", "Tus notas no se est\xC3\xA1n guardando: no se puede usar la carpeta de la extensi\xC3\xB3n."));
}

/* ---- the trash ---- */

static int in_trash;            /* it is what is being shown */
static u32 asking;              /* whether to delete this one for good */
#define ALL_OF_THEM 0xFFFFFFFFu

static void trash_button(const RidaUi *ui, const char *path) {
    char tip[80];
    int n = trash_count(path);
    if (!n) in_trash = 0;
    snprintf(tip, sizeof(tip), "%s (%d)", in_trash ? tr("Back to the notes", "Volver a las notas") : tr("Trash", "Papelera"), n);
    if (n && ui->icon_button(ui->ctx, "trash", I_TRASH, tip, in_trash)) in_trash = !in_trash, asking = 0, edit_close();
}

/* 1 = yes */
static int sure(const RidaUi *ui, const char *question) {
    void *c = ui->ctx;
    int yes;
    ui->text(c, question);
    ui->row_begin(c, NULL, 0);
    yes = ui->button(c, tr("Delete for good", "Eliminar definitivamente"));
    if (yes || ui->button(c, tr("Cancel", "Cancelar"))) asking = 0;
    ui->row_end(c);
    return yes;
}

static int newest_first(const void *a, const void *b) {
    double x = (*(Note *const *)a)->gone, y = (*(Note *const *)b)->gone;
    return (x < y) - (x > y);
}

static void trash(const RidaUi *ui, const char *path) {
    static const float wide[] = {0, 36, 36};
    void *c = ui->ctx;
    char s[200], label[160], name[120];
    int n = 0, empty = 0;
    u32 restore = 0, erase = 0;
    Note **v = k_alloc((size_t)(count + 1) * sizeof(Note *));
    for (int i = 0; i < count; i++)
        if (notes[i].gone && (!path || !strcmp(notes[i].path, path))) v[n++] = &notes[i];
    qsort(v, (size_t)n, sizeof(Note *), newest_first);
    if (asking == ALL_OF_THEM) {
        snprintf(s, sizeof(s), n == 1 ? tr("Delete 1 note for good? It cannot be brought back.", "\xC2\xBF" "Eliminar 1 nota definitivamente? No se podr\xC3\xA1 recuperar.")
                                      : tr("Delete %d notes for good? They cannot be brought back.", "\xC2\xBF" "Eliminar %d notas definitivamente? No se podr\xC3\xA1n recuperar."), n);
        ui->group_begin(c);
        empty = sure(ui, s);
        ui->group_end(c);
    } else {
        if (trash_days) snprintf(s, sizeof(s), tr("Each note is deleted for good %d days after it comes here.", "Cada nota se elimina definitivamente %d d\xC3\xAD" "as despu\xC3\xA9s de llegar aqu\xC3\xAD."), trash_days);
        else k_strlcpy(s, tr("The notes stay here until you empty the trash.", "Las notas se quedan aqu\xC3\xAD hasta que vac\xC3\xAD" "es la papelera."), sizeof(s));
        ui->muted(c, s);
        if (ui->button(c, tr("Empty the trash", "Vaciar la papelera"))) asking = ALL_OF_THEM;
    }
    for (int i = 0; i < n; i++) {
        Note *x = v[i];
        note_name(x, name, sizeof(name));
        snprintf(label, sizeof(label), "%s##gone%u", name, x->id);
        ui->group_begin(c);
        ui->group_color(c, palette[x->color]);
        ui->row_begin(c, wide, 3);
        note_place(x, s, sizeof(s));
        if (!path) snprintf(s, sizeof(s), "%.150s", x->doc);
        ui->list_item(c, label, s, 0);
        snprintf(label, sizeof(label), "restore%u", x->id);
        if (ui->icon_button(c, label, I_RESTORE, tr("Restore", "Restaurar"), 0)) restore = x->id;
        snprintf(label, sizeof(label), "erase%u", x->id);
        if (ui->icon_button(c, label, I_TRASH, tr("Delete for good", "Eliminar definitivamente"), 0)) asking = x->id;
        ui->row_end(c);
        if (*x->quote) excerpt(ui, ui->muted, x->quote, 320, "\xE2\x80\x9C", "\xE2\x80\x9D");
        if (*x->comment && (*x->title || strlen(x->comment) > 80)) excerpt(ui, ui->text, x->comment, 400, "", ""); /* or it is the name */
        if (asking == x->id && sure(ui, tr("It cannot be brought back.", "No se podr\xC3\xA1 recuperar."))) erase = x->id;
        ui->group_end(c);
    }
    k_free(v);
    /* only now: these change the array the pointers were to */
    if (restore) note_restore(restore);
    if (erase) note_erase(erase);
    if (empty) trash_empty(path);
}
static void search_box(const RidaUi *ui) {
    if (ui->text_field(ui->ctx, tr("Search", "Buscar"), query, sizeof(query))) stale = 1;
}

/* ---- side panel ---- */

static void add(Scope scope) {
    Note *n = note_create(scope);
    if (n) in_trash = 0, *query = 0, only_color = 0, stale = 1, edit_open(n, 0);
}

static void panel(void *user, const RidaUi *ui) {
    void *c = ui->ctx;
    const wchar_t *w = app->document_path(app->ctx);
    char *path = w ? k_wide_to_utf8(w) : k_strdup("");
    int n, keep = sorting;
    (void)user;
    ui->row_begin(c, NULL, 0);
    ui->heading(c, tr("Notes", "Notas"));
    ui->space(c, 8);
    if (ui->icon_button(c, "page", I_ADD, tr("Note about this page", "Nota sobre esta p\xC3\xA1gina"), 0)) add(PAGE);
    if (ui->icon_button(c, "whole", I_BOOK, tr("Note about the whole document", "Nota sobre todo el documento"), 0)) add(WHOLE);
    if (ui->icon_button(c, "export", I_EXPORT, tr("Export these notes", "Exportar estas notas"), 0)) export_file(path);
    trash_button(ui, path);
    ui->row_end(c);
    if (in_trash) {
        trash(ui, path);
        k_free(path);
        return;
    }
    search_box(ui);
    problems(ui);
    sorting = 2; /* here, always in the order of the document */
    Note **v = chosen(path, 0, &n);
    sorting = keep;
    for (int i = 0; i < n; i++) card(ui, v[i], 0);
    if (!n && *query) ui->muted(c, tr("Nothing found.", "No se ha encontrado nada."));
    else if (!n) ui->muted(c, tr("Select text and press the note button, or Ctrl+M. You can also write about the page or the whole document with the buttons above.",
                                 "Selecciona texto y pulsa el bot\xC3\xB3n de la nota, o Ctrl+M. Tambi\xC3\xA9n puedes escribir sobre la p\xC3\xA1gina o el documento entero con los botones de arriba."));
    k_free(v);
    k_free(path);
}

/* ---- page ---- */

static void page(void *user, const RidaUi *ui) {
    static const float wide[] = {0, 36, 36}, title[] = {0, 36, 36};
    void *c = ui->ctx;
    const char *const orders[] = {tr("Newest", "Recientes"), tr("Oldest", "Antiguas"), tr("In order", "En orden")};
    u32 filter[COLORS + 1] = {0xFF808080};
    char s[400], label[440], key[8];
    int n;
    (void)user;
    ui->row_begin(c, wide, trash_count(NULL) ? 3 : 2);
    ui->heading(c, in_trash ? tr("Trash of the notes", "Papelera de las notas") : tr("Notes", "Notas"));
    if (ui->icon_button(c, "export", I_EXPORT, tr("Export all as Markdown", "Exportar todas como Markdown"), 0)) export_file(NULL);
    trash_button(ui, NULL);
    ui->row_end(c);
    if (in_trash) {
        trash(ui, NULL);
        return;
    }
    search_box(ui);
    ui->row_begin(c, NULL, 0);
    if (ui->choice(c, "##sort", orders, 3, &sorting)) snprintf(key, sizeof(key), "%d", sorting), app->setting_set(app->ctx, "sort", key);
    ui->space(c, 10);
    if (ui->toggle(c, tr("By document", "Por documento"), &grouped)) app->setting_set(app->ctx, "grouped", grouped ? "1" : "0");
    ui->space(c, 10);
    memcpy(filter + 1, palette, sizeof(palette));
    app->theme_color(app->ctx, "text", filter); /* all of them */
    ui->color(c, "##filter", filter, COLORS + 1, &only_color);
    ui->row_end(c);
    problems(ui);
    Note **v = chosen(NULL, grouped, &n);
    for (int i = 0; i < n; i++) {
        if (grouped && (!i || strcmp(v[i]->path, v[i - 1]->path))) {
            int same = 1;
            while (i + same < n && !strcmp(v[i]->path, v[i + same]->path)) same++;
            ui->space(c, 8);
            ui->row_begin(c, title, 2);
            one_line(s, sizeof(s), *v[i]->doc ? v[i]->doc : v[i]->path);
            snprintf(label, sizeof(label), "%s##doc%u", s, v[i]->id);
            snprintf(s, sizeof(s), same == 1 ? tr("%.150s%s1 note", "%.150s%s1 nota") : tr("%.150s%s%d notes", "%.150s%s%d notas"), v[i]->author, *v[i]->author ? DOT : "", same);
            if (ui->list_item(c, label, s, 0)) {
                wchar_t *w = k_utf8_to_wide(v[i]->path);
                app->document_open(app->ctx, w);
                k_free(w);
            }
            snprintf(label, sizeof(label), "export%u", v[i]->id);
            if (ui->icon_button(c, label, I_EXPORT, tr("Export the notes of this document", "Exportar las notas de este documento"), 0)) export_file(v[i]->path);
            ui->row_end(c);
        }
        card(ui, v[i], !grouped);
    }
    if (!n && (*query || only_color)) ui->muted(c, tr("Nothing found.", "No se ha encontrado nada."));
    else if (!n) ui->muted(c, tr("Your notes about everything you read will be here.", "Aqu\xC3\xAD estar\xC3\xA1n tus notas sobre todo lo que lees."));
    k_free(v);
}

static void settings(void *user, const RidaUi *ui) {
    (void)user;
    if (ui->toggle(ui->ctx, tr("Mark the notes on the page", "Marcar las notas en la p\xC3\xA1gina"), &marks)) app->setting_set(app->ctx, "marks", marks ? "1" : "0");
    if (ui->toggle(ui->ctx, tr("Show a message when saving", "Mostrar un mensaje al guardar"), &confirm)) app->setting_set(app->ctx, "confirm", confirm ? "1" : "0");
    static const int days[] = {7, 30, 90, 0};
    const char *const names[] = {tr("7 days", "7 d\xC3\xAD" "as"), tr("30 days", "30 d\xC3\xAD" "as"), tr("90 days", "90 d\xC3\xAD" "as"), tr("Never", "Nunca")};
    int at = 3;
    char s[16];
    for (int i = 0; i < 3; i++) if (days[i] == trash_days) at = i;
    if (ui->choice(ui->ctx, tr("Delete for good what has been in the trash for", "Eliminar definitivamente lo que lleve en la papelera"), names, 4, &at)) {
        trash_days = days[at];
        snprintf(s, sizeof(s), "%d", trash_days);
        app->setting_set(app->ctx, "trash_days", s);
    }
}

void views_add(void) {
    const RidaView v[] = {
        {"panel", tr("Notes", "Notas"), RIDA_VIEW_SIDEBAR, I_NOTE, panel, NULL},
        {"page", tr("Notes", "Notas"), RIDA_VIEW_PAGE, I_NOTE, page, NULL},
        {"settings", tr("Notes", "Notas"), RIDA_VIEW_SETTINGS, I_NOTE, settings, NULL},
    };
    char s[8];
    if (app->setting_get(app->ctx, "sort", s, sizeof(s)) > 0) sorting = K_CLAMP(s[0] - '0', 0, 2);
    if (app->setting_get(app->ctx, "grouped", s, sizeof(s)) > 0) grouped = s[0] == '1';
    for (int i = 0; i < K_COUNT(v); i++) app->add_view(app->ctx, &v[i]);
}
