/*
 * Notes: passages of what you read, with a title and a comment of your own.
 *
 * It is also the example to start from when writing an extension, so it uses a
 * bit of everything: commands with an icon, shortcuts, views of the four kinds,
 * settings, events, files, places that follow the text and a layer on the page.
 *
 *     notes.c   commands, the note being edited, events
 *     store.c   notes.json, and the notes of version 1.0.0
 *     views.c   the side panel, the page and the settings
 *     export.c  Markdown
 *     marks.c   the marks on the pages
 */
#include "notes.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define I_NOTE "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5M12 8v5M9.500 10.500h5"

const RidaApp *app;
int confirm = 1, marks = 1, trash_days = 30;

const char *tr(const char *en, const char *es) { return strcmp(app->language(app->ctx), "es") ? en : es; }

double now(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (double)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000 - 11644473600ull);
}

void set_text(char **field, const char *value) {
    char *s = k_strdup(value ? value : "");
    k_free(*field);
    *field = s;
}

/* Runs one of the functions that fill a buffer and say how much they needed. */
static char *selection(void) {
    int n = app->selection_text(app->ctx, NULL, 0);
    char *s = k_alloc((size_t)K_MAX(n, 0) + 1);
    if (n > 0) app->selection_text(app->ctx, s, n + 1);
    for (char *c = s; *c; c++)
        if ((u8)*c < ' ') *c = ' ';
    return s;
}

static char *info(const char *key) {
    char s[600] = "";
    app->document_info(app->ctx, key, s, sizeof(s));
    return k_strdup(s);
}

int here(const Note *n) {
    const wchar_t *p = app->document_path(app->ctx);
    if (!p) return 0;
    char *u = k_wide_to_utf8(p);
    int same = !strcmp(u, n->path);
    k_free(u);
    return same;
}

/* ---- creating ---- */

Note *note_create(Scope scope) {
    const wchar_t *p = app->document_path(app->ctx);
    char where[32] = "", *quote = scope == PASSAGE ? selection() : k_strdup("");
    if (!p) {
        k_free(quote);
        return NULL;
    }
    RidaAnchor at = {app->page_current(app->ctx), -1, -1, 0, 0, 0}, a;
    int exact = 1;
    if (scope == PASSAGE) exact = app->selection_anchor(app->ctx, &a, NULL);
    else if (scope == PAGE) exact = app->view_anchor(app->ctx, &a);
    else at.page = 0;
    if (exact && scope != WHOLE) at = a;
    if (scope != WHOLE) app->place_label(app->ctx, &at, where, sizeof(where));
    Note *n = note_new();
    n->scope = scope;
    n->path = k_wide_to_utf8(p);
    n->doc = info("title");
    n->author = info("author");
    n->where = k_strdup(where);
    n->title = k_strdup("");
    n->comment = k_strdup("");
    n->quote = quote;
    n->at = at;
    n->rough = !exact && scope == PASSAGE;
    n->made = n->changed = now();
    store_changed();
    app->redraw(app->ctx);
    return n;
}

static int selected(void) { return app->selection_text(app->ctx, NULL, 0) > 0; }

/* From the bar over the text: it is saved, and there is where to write. */
static void write_note(void *user) {
    (void)user;
    Note *n = note_create(selected() ? PASSAGE : PAGE);
    if (n) edit_open(n, 1);
}

/* The shortcut only saves, without getting in the way of reading. */
static void save(void *user) {
    if (!selected()) {
        write_note(user);
        return;
    }
    if (note_create(PASSAGE) && confirm) app->notify(app->ctx, tr("Saved to your notes", "Guardado en tus notas"));
}

static void show(void *user) { (void)user, app->show_view(app->ctx, "panel"); }

/* ---- going to the place ---- */

static size_t squeeze(char *s) { /* without blanks, as anchors count */
    char *o = s;
    for (const char *p = s; *p; p++)
        if ((u8)*p > ' ' && !((u8)p[0] == 0xC2 && (u8)p[1] == 0xA0)) *o++ = *p;
        else if ((u8)*p == 0xC2) p++;
    *o = 0;
    return (size_t)(o - s);
}

void note_refine(Note *n) {
    if (!n->rough || !here(n) || n->at.page >= app->page_count(app->ctx)) return;
    int size = app->page_text(app->ctx, n->at.page, NULL, 0);
    n->rough = 0; /* once is enough: if it is not there, it is not there */
    if (size < 1 || !*n->quote) return;
    char *page = k_alloc((size_t)size + 1), *quote = k_strdup(n->quote), *at;
    app->page_text(app->ctx, n->at.page, page, size + 1);
    squeeze(page);
    if (squeeze(quote) && (at = strstr(page, quote)) != NULL) {
        RidaAnchor a = {n->at.page, 0, -1, 0, 0, 0};
        for (const char *p = page; p < at; p++) a.index += ((u8)*p & 0xC0) != 0x80;
        n->at = a;
        char where[32];
        app->place_label(app->ctx, &a, where, sizeof(where));
        set_text(&n->where, where);
    }
    k_free(page);
    k_free(quote);
    store_changed();
}

static u32 going; /* a rough one, in a document that is being opened */

void note_go(Note *n) {
    wchar_t *w = k_utf8_to_wide(n->path);
    if (n->scope == WHOLE) {
        if (here(n)) app->page_go(app->ctx, 0);
        else app->document_open(app->ctx, w);
    } else {
        note_refine(n);
        going = n->rough ? n->id : 0;
        app->document_open_at(app->ctx, w, &n->at);
    }
    k_free(w);
}

/* ---- deleting ---- */

void note_remove(u32 id) {
    Note *n = note_find(id);
    if (!n) return;
    edit_close();
    n->gone = now();
    store_changed();
    app->notify(app->ctx, tr("Note moved to the trash of the notes", "Nota movida a la papelera de las notas"));
    app->redraw(app->ctx);
}

void note_restore(u32 id) {
    Note *n = note_find(id);
    if (n) n->gone = 0, store_changed(), app->redraw(app->ctx);
}

static void erase_at(int i) {
    note_free(&notes[i]);
    memmove(&notes[i], &notes[i + 1], (size_t)(--count - i) * sizeof(*notes));
    store_changed();
}

void note_erase(u32 id) {
    for (int i = 0; i < count; i++)
        if (notes[i].id == id && notes[i].gone) {
            erase_at(i);
            break;
        }
}

static int in_trash(const Note *n, const char *path) { return n->gone && (!path || !strcmp(n->path, path)); }

int trash_count(const char *path) {
    int n = 0;
    for (int i = 0; i < count; i++) n += in_trash(&notes[i], path);
    return n;
}

void trash_empty(const char *path) {
    for (int i = count - 1; i >= 0; i--)
        if (in_trash(&notes[i], path)) erase_at(i);
}

void trash_expire(void) {
    double limit = now() - 86400.0 * trash_days;
    for (int i = count - 1; trash_days && i >= 0; i--)
        if (notes[i].gone && notes[i].gone <= limit) erase_at(i);
}

static void every_hour(void *user) {
    trash_expire();
    app->post_later(app->ctx, 3600000, every_hour, user);
}
/* ---- the note being edited ---- */

static struct { u32 id; int floating, fresh; char title[TITLE_SIZE], comment[COMMENT_SIZE]; } ed;

void edit_open(Note *n, int floating) {
    const RidaFloating f = {sizeof(f), RIDA_FLOAT_SELECTION, 0, 0, 0, 360, 0};
    edit_close();
    ed.id = n->id;
    ed.floating = floating;
    ed.fresh = 1;
    k_strlcpy(ed.title, n->title, sizeof(ed.title));
    k_strlcpy(ed.comment, n->comment, sizeof(ed.comment));
    if (floating == 1) app->show_floating(app->ctx, "editor", &f);
    app->redraw(app->ctx);
}

void edit_close(void) {
    if (ed.id && ed.floating) app->hide_view(app->ctx, "editor");
    ed.id = 0;
}

int edit_is(const Note *n, int floating) { return n && ed.id == n->id && !ed.floating == !floating; }

static void editor(void *user, const RidaUi *ui) {
    (void)user;
    Note *n = note_find(ed.id);
    if (n && ed.floating) edit_fields(ui, n, 1);
}

void edit_fields(const RidaUi *ui, Note *n, int floating) {
    static const char trash[] = "M5 7h14M10 7V4.500h4V7M7 7l.8 11.500a1.500 1.500 0 0 0 1.500 1.400h5.400a1.500 1.500 0 0 0 1.500-1.400L17 7";
    static const char copy[] = "M9.500 8.500h8A1.500 1.500 0 0 1 19 10v8a1.500 1.500 0 0 1-1.500 1.500h-8A1.500 1.500 0 0 1 8 18v-8a1.500 1.500 0 0 1 1.500-1.500zM5 15.500V6a1.500 1.500 0 0 1 1.500-1.500H14";
    static const char done[] = "M5 12.500l4.500 4.500L19 7.500";
    const char *comment = tr("Write here", "Escribe aqu\xC3\xAD");
    void *c = ui->ctx;
    int changed = 0;
    u32 id = n->id;
    ui->row_begin(c, NULL, 0);
    changed |= ui->color(c, "##color", palette, COLORS, &n->color);
    if (floating && ui->icon_button(c, "copy", copy, tr("Copy as Markdown", "Copiar como Markdown"), 0)) export_copy(n);
    if (floating && ui->icon_button(c, "remove", trash, tr("Delete", "Eliminar"), 0)) {
        ui->row_end(c);
        note_remove(id);
        return;
    }
    if (floating && ui->icon_button(c, "done", done, tr("Done", "Hecho"), 0)) {
        ui->row_end(c);
        edit_close();
        return;
    }
    ui->row_end(c);
    if (ed.fresh) ui->focus(c, comment), ed.fresh = 0;
    if (ui->text_field(c, tr("Title", "T\xC3\xADtulo"), ed.title, sizeof(ed.title))) set_text(&n->title, ed.title), changed = 1;
    if (ui->text_area(c, comment, ed.comment, sizeof(ed.comment), floating ? 4 : 5)) set_text(&n->comment, ed.comment), changed = 1;
    if (!changed) return;
    n->changed = now();
    store_changed();
}

/* ---- life ---- */

static void add_everything(void) {
    const RidaCommand c[] = {
        {"write", tr("Write a note", "Escribir una nota"), RIDA_PLACE_SELECTION, 0, 0, write_note, NULL},
        {"save", tr("Save note", "Guardar nota"), 0, 'M', RIDA_MOD_CTRL, save, NULL},
        {"show", "", 0, 'N', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, show, NULL},
    };
    const RidaView v = {"editor", "", RIDA_VIEW_FLOATING, NULL, editor, NULL};
    for (int i = 0; i < K_COUNT(c); i++) app->add_command(app->ctx, &c[i]);
    app->set_command_icon(app->ctx, "write", I_NOTE);
    app->add_view(app->ctx, &v);
    views_add();
}

static int load(const RidaApp *a) {
    char s[8];
    if (!RIDA_HAS(a, data_dir)) {
        a->notify(a->ctx, "Notes 1.1.0 needs a newer version of the reader");
        return 0;
    }
    app = a;
    if (app->setting_get(app->ctx, "confirm", s, sizeof(s)) > 0) confirm = s[0] == '1';
    if (app->setting_get(app->ctx, "marks", s, sizeof(s)) > 0) marks = s[0] == '1';
    if (app->setting_get(app->ctx, "trash_days", s, sizeof(s)) > 0) trash_days = K_CLAMP(atoi(s), 0, 3650);
    store_load();
    every_hour(NULL);
    add_everything();
    marks_start();
    return 1;
}

static void unload(void) {
    edit_close();
    store_flush();
    for (int i = 0; i < count; i++) note_free(&notes[i]);
    count = 0;
}

/* What the document is called may have been put right since. */
static void refresh(void) {
    char *doc = info("title"), *author = info("author");
    for (int i = 0; i < count; i++) {
        Note *n = &notes[i];
        if (!here(n)) continue;
        if (*doc && strcmp(n->doc, doc)) set_text(&n->doc, doc), store_changed();
        if (*author && strcmp(n->author, author)) set_text(&n->author, author), store_changed();
    }
    k_free(doc);
    k_free(author);
}

static int event(const RidaEvent *e) {
    switch (e->type) {
    case RIDA_EVENT_DOCUMENT_OPENED: {
        Note *n = note_find(going);
        if (n && here(n)) note_refine(n), note_go(n);
        going = 0;
        break;
    }
    case RIDA_EVENT_DOCUMENT_CLOSED:
        refresh();
        if (ed.floating) edit_close();
        break;
    case RIDA_EVENT_DOCUMENT_MOVED: { /* its notes go with it */
        char *to = k_wide_to_utf8(e->path);
        for (int i = 0; i < count; i++)
            if (!strcmp(notes[i].path, e->text)) set_text(&notes[i].path, to), store_changed();
        k_free(to);
        break;
    }
    case RIDA_EVENT_VIEW_CLOSED: ed.id = 0; break;
    case RIDA_EVENT_APP_CLOSING: store_flush(); break;
    case RIDA_EVENT_LANGUAGE_CHANGED: add_everything(); break; /* same ids: they are replaced */
    default: break;
    }
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t host_abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "notes", "1.2.0", load, unload, event};
    return host_abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
