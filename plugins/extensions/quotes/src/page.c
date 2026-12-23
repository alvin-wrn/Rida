/* The library of quotes: lists on one side, what is in them on the other. */
#include "quotes.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define I_QUOTE "M10.500 6.500C7 7.500 5 10 5 13.500v3A1.500 1.500 0 0 0 6.500 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14A1.500 1.500 0 0 0 9 12.500H5.200M19 6.500c-3.500 1-5.500 3.500-5.500 7v3A1.500 1.500 0 0 0 15 18h2.500a1.500 1.500 0 0 0 1.500-1.500V14a1.500 1.500 0 0 0-1.500-1.500h-3.800"
#define I_PLUS "M12 5.500v13M5.500 12h13"
#define I_UP "M5.500 14.500L12 8l6.500 6.500"
#define I_DOWN "M5.500 9.500L12 16l6.500-6.500"
#define I_EDIT "M15.500 5l3.500 3.500L9 18.500l-4.500 1 1-4.500zM13 7.500l3.500 3.500"
#define I_TRASH "M5 7h14M10 7V4.500h4V7M7 7l.8 11.500a1.500 1.500 0 0 0 1.500 1.400h5.400a1.500 1.500 0 0 0 1.500-1.400L17 7"
#define I_COPY "M9.500 8.500h8A1.500 1.500 0 0 1 19 10v8a1.500 1.500 0 0 1-1.500 1.500h-8A1.500 1.500 0 0 1 8 18v-8a1.500 1.500 0 0 1 1.500-1.500zM5 15.500V6a1.500 1.500 0 0 1 1.500-1.500H14"
#define I_EXPORT "M12 15V4.500M7.500 8.500L12 4l4.500 4.500M5 14v4a1.500 1.500 0 0 0 1.500 1.500h11A1.500 1.500 0 0 0 19 18v-4"
#define I_CHECK "M5 12.500l4.500 4.500L19 7.500"
#define I_RESTORE "M4.500 9.500h10a5 5 0 0 1 0 10H9M8.500 5.500l-4 4 4 4"
#define UNSORTED 0xFFFFFFFFu
#define TRASH 0xFFFFFFFEu

static u32 current;            /* list, 0 = all, UNSORTED or TRASH */
static char query[128], fresh_name[NAME_SIZE], rename_to[NAME_SIZE];
static u32 renaming, asking; /* asking: whether to delete it for good; TRASH = all */
static struct { u32 id; char comment[COMMENT_SIZE]; } ed;

void page_closed(void) { ed.id = 0, renaming = 0; }

void one_line(char *out, size_t size, const char *s) {
    k_strlcpy(out, s, size);
    for (char *p = out; *p; p++)
        if ((u8)*p < ' ') *p = ' ';
    for (char *p = out; (p = strstr(p, "##")) != NULL;) *p = ' '; /* it means something in labels */
}

/* "Title, Author, page 12" */
void attribution(const Quote *q, char *out, size_t size, int markdown) {
    char where[60] = "";
    if (strchr(q->where, '%')) snprintf(where, sizeof(where), ", %s", q->where);
    else if (*q->where) snprintf(where, sizeof(where), ", %s %s", tr("page", "p\xC3\xA1gina"), q->where);
    snprintf(out, size, markdown ? "%.200s%s*%.300s*%s" : "%.200s%s%.300s%s", q->author, *q->author ? ", " : "", q->doc, where);
}

/* ---- search ---- */

static int has(const char *text, const wchar_t *what) {
    wchar_t *w = k_utf8_to_wide(text);
    int at = FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, w, -1, what, -1, NULL, NULL, NULL, 0);
    k_free(w);
    return at >= 0;
}

static void search(void) {
    wchar_t *w = k_utf8_to_wide(query);
    for (int i = 0; i < count; i++) {
        Quote *q = &quotes[i];
        q->match = !*query || has(q->text, w) || has(q->comment, w) || has(q->doc, w) || has(q->author, w);
    }
    k_free(w);
}

/* ---- lists ---- */

static int list_line(const RidaUi *ui, const char *name, u32 id, int n) {
    char s[NAME_SIZE], label[NAME_SIZE + 20], detail[32];
    one_line(s, sizeof(s), name);
    snprintf(label, sizeof(label), "%s##%u", s, id);
    if (id == TRASH) snprintf(detail, sizeof(detail), n == 1 ? tr("1 deleted", "1 elemento") : tr("%d deleted", "%d elementos"), n);
    else snprintf(detail, sizeof(detail), n == 1 ? tr("1 quote", "1 cita") : tr("%d quotes", "%d citas"), n);
    if (!ui->list_item(ui->ctx, label, detail, current == id && !*query)) return 0;
    current = id;
    renaming = asking = 0;
    *query = 0;
    search();
    return 1;
}

static void lists_column(const RidaUi *ui) {
    static const float wide[] = {0, 36};
    void *c = ui->ctx;
    int all = 0, loose = 0;
    const char *hint = tr("New list", "Lista nueva");
    for (int i = 0; i < count; i++)
        if (!quotes[i].gone) all++, loose += unsorted(&quotes[i]);
    ui->heading(c, tr("Quotes", "Citas"));
    ui->row_begin(c, wide, 2);
    ui->text_field(c, hint, fresh_name, sizeof(fresh_name));
    int add = ui->icon_button(c, "add", I_PLUS, tr("Create the list", "Crear la lista"), 0);
    ui->row_end(c);
    if (*fresh_name) add |= ui->key(c, VK_RETURN, 0);
    const char *name = fresh_name + strspn(fresh_name, " ");
    if (add && *name) current = list_named(name)->id, *fresh_name = 0, *query = 0, search();
    ui->scroll_begin(c, "lists", 0);
    list_line(ui, tr("All the quotes", "Todas las citas"), 0, all);
    for (int i = 0; i < nlists; i++)
        if (!lists[i].gone) list_line(ui, lists[i].name, lists[i].id, list_size(lists[i].id));
    if (loose) list_line(ui, tr("In no list", "En ninguna lista"), UNSORTED, loose);
    if (trash_count()) list_line(ui, tr("Trash", "Papelera"), TRASH, trash_count());
    else if (current == TRASH) current = 0;
    ui->scroll_end(c);
}

static void move_list(u32 id, int by) {
    int i = 0, k;
    while (i < nlists && lists[i].id != id) i++;
    for (k = i + by; k >= 0 && k < nlists && lists[k].gone; k += by) {}
    if (i >= nlists || k < 0 || k >= nlists) return;
    List t = lists[i];
    lists[i] = lists[k], lists[k] = t;
    store_changed();
}

/* Its name, and what can be done with it. */
static void list_head(const RidaUi *ui, List *l) {
    static const float wide[] = {0, 36, 36, 36, 36, 36}, edit[] = {0, 36};
    void *c = ui->ctx;
    u32 id = l->id;
    if (renaming == id) {
        ui->row_begin(c, edit, 2);
        ui->text_field(c, tr("Name of the list", "Nombre de la lista"), rename_to, sizeof(rename_to));
        int done = ui->icon_button(c, "done", I_CHECK, tr("Done", "Hecho"), 0);
        ui->row_end(c);
        if (done | ui->key(c, VK_RETURN, 0)) {
            const char *s = rename_to + strspn(rename_to, " ");
            if (*s) set_text(&l->name, s), store_changed();
            renaming = 0;
        } else if (ui->key(c, VK_ESCAPE, 0)) {
            renaming = 0;
        }
        return;
    }
    ui->row_begin(c, wide, 6);
    ui->heading(c, l->name);
    if (ui->icon_button(c, "rename", I_EDIT, tr("Rename", "Cambiar el nombre"), 0)) {
        renaming = id;
        k_strlcpy(rename_to, l->name, sizeof(rename_to));
        ui->focus(c, tr("Name of the list", "Nombre de la lista"));
    }
    if (ui->icon_button(c, "up", I_UP, tr("Move up", "Subir"), 0)) move_list(id, -1);
    if (ui->icon_button(c, "down", I_DOWN, tr("Move down", "Bajar"), 0)) move_list(id, 1);
    if (ui->icon_button(c, "export", I_EXPORT, tr("Export as Markdown", "Exportar como Markdown"), 0)) export_file(id);
    if (ui->icon_button(c, "delete", I_TRASH, tr("Delete the list", "Eliminar la lista"), 0)) remove_list(id), current = 0;
    ui->row_end(c);
}

/* ---- quotes ---- */

static void names_of(const Quote *q, KBuf *b) {
    for (int i = 0; i < q->n; i++) {
        const List *l = list_find(q->in[i]);
        if (!l || l->gone) continue;
        k_buf_str(b, "  \xC2\xB7  ");
        k_buf_str(b, l->name);
    }
}

static void card(const RidaUi *ui, Quote *q, int show_lists) {
    static const float wide[] = {0, 32, 32, 32};
    void *c = ui->ctx;
    char label[400], s[700];
    KBuf b = {0};
    int open = ed.id == q->id;
    u32 id = q->id;
    ui->group_begin(c);
    snprintf(label, sizeof(label), "text%u", id);
    char *text = k_strndup(q->text, open ? 20000 : 1500);
    if (ui->passage(c, label, text, open ? 0 : 8)) quote_go(q);
    k_free(text);
    if (*q->comment && !open) {
        char *cut = k_strndup(q->comment, 600);
        ui->muted(c, cut);
        k_free(cut);
    }
    if (*q->author) k_buf_str(&b, q->author), k_buf_str(&b, *q->where ? "  \xC2\xB7  " : "");
    if (*q->where && !strchr(q->where, '%')) k_buf_str(&b, tr("page ", "p\xC3\xA1gina "));
    k_buf_str(&b, q->where);
    if (show_lists) names_of(q, &b);
    char *from = k_buf_cstr(&b);
    ui->row_begin(c, wide, 4);
    one_line(s, 300, *q->doc ? q->doc : q->path);
    snprintf(label, sizeof(label), "%.300s##from%u", s, id);
    if (ui->list_item(c, label, from, 0)) quote_go(q);
    k_free(from);
    snprintf(label, sizeof(label), "edit%u", id);
    int edit = ui->icon_button(c, label, open ? I_CHECK : I_EDIT, open ? tr("Done", "Hecho") : tr("Comment and lists", "Comentario y listas"), 0);
    snprintf(label, sizeof(label), "copy%u", id);
    if (ui->icon_button(c, label, I_COPY, tr("Copy with its source", "Copiar con su procedencia"), 0)) export_copy(q);
    snprintf(label, sizeof(label), "remove%u", id);
    int remove = ui->icon_button(c, label, I_TRASH, tr("Delete the quote", "Eliminar la cita"), 0);
    ui->row_end(c);
    if (open) {
        if (ui->text_area(c, tr("Your comment", "Tu comentario"), ed.comment, sizeof(ed.comment), 3)) set_text(&q->comment, ed.comment), store_changed();
        ui->row_begin(c, NULL, 0);
        for (int i = 0; i < nlists; i++) {
            if (lists[i].gone) continue;
            int in = in_list(q, lists[i].id);
            one_line(s, NAME_SIZE, lists[i].name);
            snprintf(label, sizeof(label), "%.110s##in%u", s, lists[i].id);
            if (ui->toggle(c, label, &in)) put_in(q, lists[i].id, in);
            ui->space(c, 8);
        }
        ui->row_end(c);
    }
    ui->group_end(c);
    if (remove) {
        remove_quote(id);
        if (open) ed.id = 0;
    } else if (edit && open) {
        ed.id = 0;
    } else if (edit) {
        ed.id = id;
        k_strlcpy(ed.comment, q->comment, sizeof(ed.comment));
    }
}

/* ---- the trash ---- */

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

/* 1 = restore, 2 = delete for good */
static int gone_card(const RidaUi *ui, u32 id, const char *name, const char *detail, const char *text) {
    static const float wide[] = {0, 36, 36};
    void *c = ui->ctx;
    char s[200], label[240];
    int what = 0;
    u32 key = id << 1 | (text != NULL); /* lists and quotes count apart */
    one_line(s, sizeof(s), name);
    snprintf(label, sizeof(label), "%s##gone%u", s, key);
    ui->group_begin(c);
    ui->row_begin(c, wide, 3);
    ui->list_item(c, label, detail, 0);
    snprintf(label, sizeof(label), "restore%u", key);
    if (ui->icon_button(c, label, I_RESTORE, tr("Restore", "Restaurar"), 0)) what = 1;
    snprintf(label, sizeof(label), "erase%u", key);
    if (ui->icon_button(c, label, I_TRASH, tr("Delete for good", "Eliminar definitivamente"), 0)) asking = key;
    ui->row_end(c);
    if (text) {
        char *cut = k_strndup(text, 600);
        ui->muted(c, cut);
        k_free(cut);
    }
    if (asking == key && sure(ui, tr("It cannot be brought back.", "No se podr\xC3\xA1 recuperar."))) what = 2;
    ui->group_end(c);
    return what;
}

static void trash_column(const RidaUi *ui) {
    void *c = ui->ctx;
    char s[200];
    int n = trash_count(), empty = 0, what;
    ui->heading(c, tr("Trash of the quotes", "Papelera de las citas"));
    if (asking == TRASH) {
        snprintf(s, sizeof(s), n == 1 ? tr("Delete it for good? It cannot be brought back.", "\xC2\xBF" "Eliminarlo definitivamente? No se podr\xC3\xA1 recuperar.")
                                      : tr("Delete these %d for good? They cannot be brought back.", "\xC2\xBF" "Eliminar estos %d definitivamente? No se podr\xC3\xA1n recuperar."), n);
        ui->group_begin(c);
        empty = sure(ui, s);
        ui->group_end(c);
    } else {
        if (trash_days) snprintf(s, sizeof(s), tr("What is here is deleted for good after %d days.", "Lo que hay aqu\xC3\xAD se elimina definitivamente a los %d d\xC3\xAD" "as."), trash_days);
        else k_strlcpy(s, tr("What is here stays until you empty the trash.", "Lo que hay aqu\xC3\xAD se queda hasta que vac\xC3\xAD" "es la papelera."), sizeof(s));
        ui->muted(c, s);
        if (ui->button(c, tr("Empty the trash", "Vaciar la papelera"))) asking = TRASH;
    }
    ui->scroll_begin(c, "trash", 0);
    for (int i = nlists - 1; i >= 0; i--) {
        if (!lists[i].gone) continue;
        what = gone_card(ui, lists[i].id, lists[i].name, tr("List", "Lista"), NULL);
        if (what == 1) lists[i].gone = 0, store_changed();
        if (what == 2) erase_list(lists[i].id);
    }
    for (int i = count - 1; i >= 0; i--) {
        if (!quotes[i].gone) continue;
        what = gone_card(ui, quotes[i].id, *quotes[i].doc ? quotes[i].doc : quotes[i].path, quotes[i].author, quotes[i].text);
        if (what == 1) quotes[i].gone = 0, store_changed();
        if (what == 2) erase_quote(quotes[i].id);
    }
    ui->scroll_end(c);
    if (empty) trash_empty();
}

static void settings(void *user, const RidaUi *ui) {
    static const int days[] = {7, 30, 90, 0};
    const char *const names[] = {tr("7 days", "7 d\xC3\xAD" "as"), tr("30 days", "30 d\xC3\xAD" "as"), tr("90 days", "90 d\xC3\xAD" "as"), tr("Never", "Nunca")};
    int at = 3;
    char s[16];
    (void)user;
    for (int i = 0; i < 3; i++) if (days[i] == trash_days) at = i;
    if (!ui->choice(ui->ctx, tr("Delete for good what has been in the trash for", "Eliminar definitivamente lo que lleve en la papelera"), names, 4, &at)) return;
    trash_days = days[at];
    snprintf(s, sizeof(s), "%d", trash_days);
    app->setting_set(app->ctx, "trash_days", s);
}

static void quotes_column(const RidaUi *ui) {
    static const float wide[] = {0, 36};
    void *c = ui->ctx;
    char s[200];
    int n = 0;
    if (ui->text_field(c, tr("Search in all the quotes", "Buscar en todas las citas"), query, sizeof(query))) search();
    List *l = *query || current == UNSORTED ? NULL : list_find(current);
    if (l && l->gone) l = NULL, current = 0;
    if (l) {
        list_head(ui, l);
    } else {
        ui->row_begin(c, wide, 2);
        ui->heading(c, *query ? tr("Found", "Encontradas") : current == UNSORTED ? tr("In no list", "En ninguna lista") : tr("All the quotes", "Todas las citas"));
        if (!*query && !current && ui->icon_button(c, "export", I_EXPORT, tr("Export all as Markdown", "Exportar todas como Markdown"), 0)) export_file(0);
        ui->row_end(c);
    }
    if (store_problem()) ui->text(c, store_problem());
    if (store_failing()) ui->text(c, tr("Your quotes are not being saved: the folder of the extension cannot be used.", "Tus citas no se est\xC3\xA1n guardando: no se puede usar la carpeta de la extensi\xC3\xB3n."));
    snprintf(s, sizeof(s), "quotes%u", *query ? 1 : current);
    ui->scroll_begin(c, s, 0);
    for (int i = count - 1; i >= 0; i--) { /* the newest first */
        Quote *q = &quotes[i];
        if (q->gone || (*query && !q->match && ed.id != q->id)) continue;
        if (!*query && current && (current == UNSORTED ? !unsorted(q) : !in_list(q, current))) continue;
        card(ui, q, !current || *query);
        n++;
    }
    if (!n && *query) ui->muted(c, tr("Nothing found.", "No se ha encontrado nada."));
    else if (!n) ui->muted(c, tr("Select text while reading and press the quote button, or Ctrl+Q, to keep it in a list. Ctrl+Shift+Q adds it straight to the last one.",
                                 "Selecciona texto al leer y pulsa el bot\xC3\xB3n de la cita, o Ctrl+Q, para guardarla en una lista. Ctrl+Shift+Q la a\xC3\xB1" "ade directamente a la \xC3\xBAltima."));
    ui->scroll_end(c);
}

static void page(void *user, const RidaUi *ui) {
    const float wide[] = {ui->width > 640 ? 230 : ui->width * 0.33f, 0};
    (void)user;
    ui->columns_begin(ui->ctx, wide, 2);
    lists_column(ui);
    ui->column_next(ui->ctx);
    if (current == TRASH && !*query) trash_column(ui);
    else quotes_column(ui);
    ui->columns_end(ui->ctx);
}

void page_add_view(void) {
    const RidaView v = {"page", tr("Quotes", "Citas"), RIDA_VIEW_PAGE, I_QUOTE, page, NULL};
    const RidaView w = {"settings", tr("Quotes", "Citas"), RIDA_VIEW_SETTINGS, I_QUOTE, settings, NULL};
    app->add_view(app->ctx, &v);
    app->add_view(app->ctx, &w);
}
