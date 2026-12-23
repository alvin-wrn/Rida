/*
 * Notes: keeps passages of what you read. It is also the example to start from
 * when writing an extension, so it uses a bit of everything: a command over the
 * selection, a shortcut, a side panel tab, a page, settings and events.
 */
#include "kit/base.h"
#include "rida/extension.h"

#include <stdio.h>
#include <stdlib.h>

#define MAX_NOTES 2000

typedef struct Note {
    char *path, *text; /* UTF-8 */
    int page;
} Note;

static const RidaApp *app;
static Note notes[MAX_NOTES];
static int count;
static int confirm = 1, newest_first = 1; /* settings */
static int selected_words, go_to = -1;

static const char *tr(const char *en, const char *es) { return strcmp(app->language(app->ctx), "es") ? en : es; }

/* ---- storage: one value, fields split by control characters ---- */

static void store(void) {
    KBuf b = {0};
    char page[16];
    for (int i = 0; i < count; i++) {
        snprintf(page, sizeof(page), "\x1f%d\x1f", notes[i].page);
        k_buf_str(&b, notes[i].path);
        k_buf_str(&b, page);
        k_buf_str(&b, notes[i].text);
        k_buf_str(&b, "\x1e");
    }
    char *s = k_buf_cstr(&b);
    app->setting_set(app->ctx, "notes", s);
    k_free(s);
}

static void restore(void) {
    int n = app->setting_get(app->ctx, "notes", NULL, 0);
    if (n <= 0) return;
    char *s = k_alloc((size_t)n + 1), *p = s;
    app->setting_get(app->ctx, "notes", s, n + 1);
    while (count < MAX_NOTES) {
        char *end = strchr(p, '\x1e'), *a = strchr(p, '\x1f'), *b = a ? strchr(a + 1, '\x1f') : NULL;
        if (!end || !b || b > end) break;
        *end = *a = *b = 0;
        notes[count].path = k_strdup(p);
        notes[count].page = atoi(a + 1);
        notes[count++].text = k_strdup(b + 1);
        p = end + 1;
    }
    k_free(s);
}

static void drop(int i) {
    k_free(notes[i].path);
    k_free(notes[i].text);
    memmove(notes + i, notes + i + 1, (size_t)(--count - i) * sizeof(Note));
}

static char *current_path(void) {
    const wchar_t *p = app->document_path(app->ctx);
    return p ? k_wide_to_utf8(p) : NULL;
}

/* ---- commands ---- */

static void save_selection(void *user) {
    (void)user;
    int n = app->selection_text(app->ctx, NULL, 0);
    char *path = current_path();
    if (n < 1 || !path || count == MAX_NOTES) {
        k_free(path);
        return;
    }
    char *s = k_alloc((size_t)n + 1);
    app->selection_text(app->ctx, s, n + 1);
    for (char *c = s; *c; c++)
        if ((unsigned char)*c < ' ') *c = ' ';
    notes[count].path = path;
    notes[count].text = s;
    notes[count++].page = app->page_current(app->ctx);
    store();
    if (confirm) app->notify(app->ctx, tr("Saved to your notes", "Guardado en tus notas"));
    app->redraw(app->ctx);
}

static void show_panel(void *user) {
    (void)user;
    app->show_view(app->ctx, "panel");
}

/* ---- views ---- */

static const char *file_name(const char *path) {
    const char *a = strrchr(path, '\\');
    return a ? a + 1 : path;
}

static void list(const RidaUi *ui, const char *only) {
    int shown = 0, remove = -1;
    char s[300], label[64];
    for (int k = 0; k < count; k++) {
        int i = newest_first ? count - 1 - k : k;
        const Note *n = &notes[i];
        if (only && strcmp(n->path, only)) continue;
        if (++shown > 200) break;
        ui->group_begin(ui->ctx);
        snprintf(s, sizeof(s), only ? "%s %d" : "%s %d  \xC2\xB7  %s", tr("Page", "P\xC3\xA1gina"), n->page + 1, only ? "" : file_name(n->path));
        snprintf(label, sizeof(label), "##open%d", i);
        KBuf b = {0};
        k_buf_str(&b, s);
        k_buf_str(&b, label);
        char *title = k_buf_cstr(&b);
        if (ui->list_item(ui->ctx, title, NULL, 0)) {
            if (only) {
                app->page_go(app->ctx, n->page);
            } else {
                wchar_t *w = k_utf8_to_wide(n->path);
                go_to = n->page;
                app->document_open(app->ctx, w);
                k_free(w);
            }
        }
        k_free(title);
        ui->text(ui->ctx, n->text);
        snprintf(label, sizeof(label), "%s##del%d", tr("Delete", "Eliminar"), i);
        if (ui->button(ui->ctx, label)) remove = i;
        ui->group_end(ui->ctx);
        ui->space(ui->ctx, 8);
    }
    if (!shown) ui->muted(ui->ctx, tr("Select text while reading and press Save note.", "Selecciona texto al leer y pulsa Guardar nota."));
    if (remove >= 0) {
        drop(remove);
        store();
    }
}

static void panel(void *user, const RidaUi *ui) {
    (void)user;
    char s[80], *path = current_path();
    ui->heading(ui->ctx, tr("Notes", "Notas"));
    if (selected_words) {
        snprintf(s, sizeof(s), tr("%d words selected", "%d palabras seleccionadas"), selected_words);
        ui->muted(ui->ctx, s);
        if (ui->button(ui->ctx, tr("Save note", "Guardar nota"))) save_selection(NULL);
        ui->space(ui->ctx, 8);
    }
    list(ui, path ? path : "");
    k_free(path);
}

static void page(void *user, const RidaUi *ui) {
    (void)user;
    ui->heading(ui->ctx, tr("All your notes", "Todas tus notas"));
    list(ui, NULL);
}

static void settings(void *user, const RidaUi *ui) {
    (void)user;
    if (ui->toggle(ui->ctx, tr("Show a message when saving", "Mostrar un mensaje al guardar"), &confirm))
        app->setting_set(app->ctx, "confirm", confirm ? "1" : "0");
    if (ui->toggle(ui->ctx, tr("Newest first", "Primero las m\xC3\xA1s recientes"), &newest_first))
        app->setting_set(app->ctx, "newest", newest_first ? "1" : "0");
}

/* ---- life ---- */

static void add_everything(void) {
    static const char icon[] = "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5M8.500 8.500h7M8.500 12h4.500";
    const RidaCommand save = {"save", tr("Save note", "Guardar nota"), RIDA_PLACE_SELECTION, 'M', RIDA_MOD_CTRL, save_selection, NULL};
    const RidaCommand show = {"show", "", 0, 'N', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, show_panel, NULL};
    const RidaView v[] = {
        {"panel", tr("Notes", "Notas"), RIDA_VIEW_SIDEBAR, icon, panel, NULL},
        {"page", tr("Notes", "Notas"), RIDA_VIEW_PAGE, icon, page, NULL},
        {"settings", tr("Notes", "Notas"), RIDA_VIEW_SETTINGS, icon, settings, NULL},
    };
    app->add_command(app->ctx, &save);
    app->add_command(app->ctx, &show);
    for (int i = 0; i < K_COUNT(v); i++) app->add_view(app->ctx, &v[i]);
}

static int load(const RidaApp *a) {
    char s[8];
    app = a;
    if (app->setting_get(app->ctx, "confirm", s, sizeof(s)) > 0) confirm = s[0] == '1';
    if (app->setting_get(app->ctx, "newest", s, sizeof(s)) > 0) newest_first = s[0] == '1';
    restore();
    add_everything();
    return 1;
}

static void unload(void) {
    while (count) drop(count - 1);
}

static int event(const RidaEvent *e) {
    switch (e->type) {
    case RIDA_EVENT_SELECTION_CHANGED:
        selected_words = 0;
        for (const char *s = e->text ? e->text : ""; *s; s++)
            selected_words += (unsigned char)*s > ' ' && (!s[1] || (unsigned char)s[1] <= ' ');
        break;
    case RIDA_EVENT_DOCUMENT_OPENED:
        if (go_to >= 0) app->page_go(app->ctx, go_to);
        go_to = -1;
        break;
    case RIDA_EVENT_DOCUMENT_MOVED: { /* its notes go with it */
        int moved = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(notes[i].path, e->text)) continue;
            k_free(notes[i].path);
            notes[i].path = k_wide_to_utf8(e->path);
            moved = 1;
        }
        if (moved) store();
        break;
    }
    case RIDA_EVENT_LANGUAGE_CHANGED: add_everything(); break; /* same ids: they are replaced */
    default: break;
    }
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t host_abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "notes", "1.0.0", load, unload, event};
    return host_abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
