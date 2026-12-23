/* The tools, the note being written, and the list of the side panel. */
#include "draw.h"

#include <stdio.h>
#include <stdlib.h>

#define I_PEN "M15.500 5l3.500 3.500L9 18.500l-4.500 1 1-4.500zM13 7.500l3.500 3.500"
#define I_MARKER "M14.500 4.500l5 5-8 8H6.500v-5zM12 7l5 5M4.500 20.500h15"
#define I_LINE "M5 19L19 5"
#define I_ARROW "M5.500 18.500l13-13M10 5.500h8.500V14"
#define I_RECT "M5.500 6.500h13a1 1 0 0 1 1 1v9a1 1 0 0 1-1 1h-13a1 1 0 0 1-1-1v-9a1 1 0 0 1 1-1z"
#define I_ELLIPSE "M12 6a8.500 6.500 0 1 0 0 13 8.500 6.500 0 1 0 0-13z"
#define I_ERASER "M9.500 19L4.700 14.200a1.500 1.500 0 0 1 0-2.100l7.400-7.400a1.500 1.500 0 0 1 2.100 0l5.100 5.100a1.500 1.500 0 0 1 0 2.100L12.200 19zM8.300 8.500l7.200 7.200M12.200 19h7.300"
#define I_NOTE "M4.500 8V6A1.500 1.500 0 0 1 6 4.500h2M12 4.500h2M18 4.500a1.500 1.500 0 0 1 1.500 1.500v2M4.500 12v2M4.500 18A1.500 1.500 0 0 0 6 19.500h2M12.500 19.500h7V12.500h-7zM15 15h2.500M15 17h1.500"
#define I_UNDO "M9 6L4.500 10.500 9 15M4.500 10.500H15a4.500 4.500 0 0 1 0 9h-3"
#define I_REDO "M15 6l4.500 4.500L15 15M19.500 10.500H9a4.500 4.500 0 0 0 0 9h3"
#define I_TRASH "M5 7h14M10 7V4.500h4V7M7 7l.8 11.500a1.500 1.500 0 0 0 1.500 1.400h5.400a1.500 1.500 0 0 0 1.500-1.400L17 7"
#define I_CLOSE "M7 7l10 10M17 7L7 17"
#define I_COPY "M9.500 8.500h8A1.500 1.500 0 0 1 19 10v8a1.500 1.500 0 0 1-1.500 1.500h-8A1.500 1.500 0 0 1 8 18v-8a1.500 1.500 0 0 1 1.500-1.500zM5 15.500V6a1.500 1.500 0 0 1 1.500-1.500H14"
#define I_EYE "M3.500 12C5.500 8 8.500 6 12 6s6.500 2 8.500 6c-2 4-5 6-8.500 6s-6.500-2-8.500-6zM12 9.300a2.700 2.700 0 1 0 0 5.400 2.700 2.700 0 1 0 0-5.400z"

static void set(const char *key, const char *value) { app->setting_set(app->ctx, key, value); }

/* Books that adapt have chapters instead of pages. */
static int adapts(void) {
    RidaAnchor a = {app->page_current(app->ctx), -1, -1, 0, 0, 0};
    char s[16];
    return app->place_label(app->ctx, &a, s, sizeof(s)) > 0 && strchr(s, '%') != NULL;
}

/* Ink is seen here in the colour of the text. */
static const u32 *swatches(void) {
    static u32 c[COLORS];
    memcpy(c, palette, sizeof(c));
    app->theme_color(app->ctx, "text", &c[0]);
    return c;
}

/* ---- tools ---- */
static void remember_tool(void) {
    char key[16], s[64];
    snprintf(key, sizeof(key), "tool.%d", (int)tool);
    snprintf(s, sizeof(s), "%d %.2f %.2f", tools[tool].color, (double)tools[tool].width, (double)tools[tool].opacity);
    set(key, s);
}

static void clear_page(int page, int notes) {
    u32 *ids = k_alloc((size_t)(doc.n + 1) * sizeof(u32));
    int n = 0;
    items_locate();
    for (int i = 0; i < doc.n; i++)
        if (!doc.items[i].gone && doc.items[i].page == page && (notes || doc.items[i].tool != NOTE)) ids[n++] = doc.items[i].id;
    items_remove(ids, n);
    k_free(ids);
}

static void tools_view(void *user, const RidaUi *ui) {
    static const char *const icons[TOOLS] = {I_PEN, I_MARKER, I_LINE, I_ARROW, I_RECT, I_ELLIPSE, I_ERASER, I_NOTE};
    static const char *const en[TOOLS] = {"Pen (P)", "Highlighter (H)", "Line (L)", "Arrow (A)", "Rectangle (R)", "Ellipse (O)", "Eraser (E)", "Note on an area (N)"};
    static const char *const es[TOOLS] = {"Lápiz (P)", "Marcador (H)", "Línea (L)", "Flecha (A)", "Rectángulo (R)", "Elipse (O)", "Goma (E)", "Nota sobre una zona (N)"};
    ToolState *t = &tools[tool];
    void *c = ui->ctx;
    int changed = 0;
    (void)user;
    const float wide[] = {36, 36, 36, 36, 36, 36, 36, 36, 6, 36, 36, 36, 0, 36};
    ui->row_begin(c, wide, K_COUNT(wide));
    for (int i = 0; i < TOOLS; i++)
        if (ui->icon_button(c, icons[i], icons[i], tr(en[i], es[i]), tool == (Tool)i)) canvas_tool((Tool)i);
    ui->space(c, 10);
    if (ui->icon_button(c, "undo", I_UNDO, tr("Undo (Ctrl+Z)", "Deshacer (Ctrl+Z)"), 0)) undo_step(0);
    if (ui->icon_button(c, "redo", I_REDO, tr("Redo (Ctrl+Y)", "Rehacer (Ctrl+Y)"), 0)) undo_step(1);
    if (ui->icon_button(c, "clear", I_TRASH, adapts() ? tr("Delete the drawings of this chapter", "Eliminar los dibujos de este capítulo")
                                                      : tr("Delete the drawings of this page", "Eliminar los dibujos de esta página"), 0)) {
        clear_page(app->page_current(app->ctx), 0);
        app->notify(app->ctx, tr("Drawings deleted. Ctrl+Z brings them back", "Dibujos eliminados. Ctrl+Z los recupera"));
    }
    ui->space(c, 10);
    if (ui->icon_button(c, "close", I_CLOSE, tr("Stop drawing (Esc)", "Dejar de dibujar (Esc)"), 0)) {
        canvas_mode(0);
        return;
    }
    ui->row_end(c);
    ui->row_begin(c, NULL, 0);
    if (tool == ERASER) {
        const char *const how[] = {tr("Whole line", "Línea entera"), tr("Only what it touches", "Solo lo que toca")};
        if (ui->choice(c, "##eraser", how, 2, &partial)) set("partial", partial ? "1" : "0");
        ui->space(c, 10);
        changed |= ui->slider(c, tr("Size##eraser", "Tamaño##eraser"), &t->width, 4, 60);
    } else {
        changed |= ui->color(c, "##color", swatches(), COLORS, &t->color);
        ui->space(c, 6);
        if (tool != NOTE) {
            changed |= ui->slider(c, tr("Width", "Grosor"), &t->width, tool == MARKER ? 6 : 0.5f, tool == MARKER ? 40 : 12);
            changed |= ui->slider(c, tr("Opacity", "Opacidad"), &t->opacity, 0.1f, 1);
        }
    }
    ui->row_end(c);
    if (tool == NOTE) ui->muted(c, tr("Drag over an area to write a note there", "Arrastra sobre una zona para escribir una nota ahí"));
    if (changed) remember_tool();
}

void tools_show(int on) {
    RidaFloating f = {sizeof(f), RIDA_FLOAT_TOP, 0, 0, 0, 680, 1};
    if (on) app->show_floating(app->ctx, "tools", &f);
    else app->hide_view(app->ctx, "tools");
    app->set_command_state(app->ctx, "draw", on);
}

/* ---- the note being written ---- */

static struct { u32 id; int dirty, waiting, fresh; char title[TITLE_SIZE], text[TEXT_SIZE]; } ed;

u32 editor_item(void) { return ed.id; }

static void editor_save(void) {
    Item *it = ed.dirty ? item_find(ed.id) : NULL;
    ed.dirty = 0;
    if (!it) return;
    k_free(it->title), k_free(it->text);
    it->title = k_strdup(ed.title);
    it->text = k_strdup(ed.text);
    store_put(it);
}

static void editor_later(void *user) {
    (void)user;
    ed.waiting = 0;
    editor_save();
}

void editor_close(void) {
    editor_save();
    if (ed.id) app->hide_view(app->ctx, "editor");
    ed.id = 0;
}

void editor_open(Item *it) {
    editor_close();
    ed.id = it->id;
    ed.fresh = !(it->title && *it->title) && !(it->text && *it->text);
    k_strlcpy(ed.title, it->title ? it->title : "", sizeof(ed.title));
    k_strlcpy(ed.text, it->text ? it->text : "", sizeof(ed.text));
    RidaFloating f = {sizeof(f), RIDA_FLOAT_POINT, it->page, 0, 0, 392, 0};
    if (it->found) {
        f.x = it->place.x + (it->box[0] + it->box[2]) / 2 * it->place.scale;
        f.y = it->place.y + it->box[3] * it->place.scale;
    }
    app->show_floating(app->ctx, "editor", &f);
}

static void editor_view(void *user, const RidaUi *ui) {
    void *c = ui->ctx;
    Item *it = item_find(ed.id);
    int changed = 0;
    (void)user;
    if (!it || it->gone) return;
    ui->row_begin(c, NULL, 0);
    changed |= ui->color(c, "##color", swatches(), COLORS, &it->color);
    if (ui->icon_button(c, "copy", I_COPY, tr("Copy the text", "Copiar el texto"), 0)) {
        KBuf b = {0};
        k_buf_str(&b, ed.title);
        if (*ed.title && *ed.text) k_buf_str(&b, "\n\n");
        k_buf_str(&b, ed.text);
        char *s = k_buf_cstr(&b);
        app->clipboard_set(app->ctx, s);
        app->notify(app->ctx, tr("Copied", "Copiado"));
        k_free(s);
    }
    if (ui->icon_button(c, "delete", I_TRASH, tr("Delete the note", "Eliminar la nota"), 0)) {
        u32 id = ed.id;
        ui->row_end(c);
        items_remove(&id, 1);
        app->notify(app->ctx, tr("Note deleted. The side panel can bring it back", "Nota eliminada. El panel lateral puede recuperarla"));
        return;
    }
    ui->row_end(c);
    if (ed.fresh) ui->focus(c, tr("Title", "Título")), ed.fresh = 0;
    changed |= ui->text_field(c, tr("Title", "Título"), ed.title, sizeof(ed.title));
    changed |= ui->text_area(c, tr("Write here", "Escribe aquí"), ed.text, sizeof(ed.text), 5);
    if (!changed) return;
    ed.dirty = 1;
    if (!ed.waiting) ed.waiting = 1, app->post_later(app->ctx, 700, editor_later, NULL);
}

/* ---- side panel ---- */

typedef struct Group { int page, strokes, notes; u32 first; float y; } Group;

static int cmp_group(const void *a, const void *b) { return ((const Group *)a)->page - ((const Group *)b)->page; }

static float top_of(const Item *it) { return it->found ? it->place.y + it->box[1] * it->place.scale : 1e30f; }

static int cmp_item(const void *a, const void *b) {
    const Item *x = *(Item *const *)a, *y = *(Item *const *)b;
    float u = top_of(x), v = top_of(y);
    return x->page != y->page ? x->page - y->page : u != v ? (u > v) - (u < v) : (x->id > y->id) - (x->id < y->id);
}

static void one_line(char *out, size_t size, const char *s) {
    k_strlcpy(out, s ? s : "", size);
    for (char *p = out; *p; p++)
        if ((u8)*p < ' ') *p = ' ';
    for (char *p = out; (p = strstr(p, "##")) != NULL;) *p = ' '; /* it means something in labels */
}

static void amount(char *out, size_t size, int strokes, int notes) {
    char a[64] = "", b[64] = "";
    if (strokes) snprintf(a, sizeof(a), strokes == 1 ? tr("1 drawing", "1 dibujo") : tr("%d drawings", "%d dibujos"), strokes);
    if (notes) snprintf(b, sizeof(b), notes == 1 ? tr("1 note", "1 nota") : tr("%d notes", "%d notas"), notes);
    snprintf(out, size, "%s%s%s", a, strokes && notes ? ", " : "", b);
}

static void side_view(void *user, const RidaUi *ui) {
    void *c = ui->ctx;
    char s[300], label[340], detail[160];
    const float wide[] = {0, 36};
    int in_chapters = adapts(), notes = 0, unknown = 0, clear = -1;
    u32 go = 0, remove = 0;
    (void)user;
    ui->row_begin(c, NULL, 0);
    ui->heading(c, tr("Drawings", "Dibujos"));
    ui->space(c, 8);
    if (ui->icon_button(c, "draw", I_PEN, tr("Draw on the page", "Dibujar en la página"), drawing)) canvas_mode(!drawing);
    if (ui->icon_button(c, "area", I_NOTE, tr("Write a note on an area", "Escribir una nota sobre una zona"), 0)) canvas_tool(NOTE), canvas_mode(1);
    if (ui->icon_button(c, "eye", I_EYE, hidden ? tr("Show the drawings", "Mostrar los dibujos") : tr("Hide the drawings", "Ocultar los dibujos"), !hidden)) hidden = !hidden;
    ui->row_end(c);
    if (store_failing()) ui->text(c, tr("What you draw is not being saved: the folder of the extension cannot be written.", "Lo que dibujas no se está guardando: no se puede escribir en la carpeta de la extensión."));
    int removed = removed_count();
    if (removed) {
        snprintf(s, sizeof(s), removed == 1 ? tr("1 deleted", "1 eliminado") : tr("%d deleted", "%d eliminados"), removed);
        ui->group_begin(c);
        ui->row_begin(c, NULL, 0);
        ui->text(c, s);
        ui->space(c, 8);
        if (ui->button(c, tr("Undo", "Deshacer"))) undo_step(0);
        ui->row_end(c);
        ui->group_end(c);
    }
    if (hidden) ui->muted(c, tr("The drawings are hidden.", "Los dibujos están ocultos."));

    items_locate();
    Group *g = NULL;
    Item **all = k_alloc((size_t)(doc.n + 1) * sizeof(Item *));
    int n = 0, cap = 0;
    for (int i = 0; i < doc.n; i++) {
        Item *it = &doc.items[i];
        int k = 0;
        if (it->gone || it->fresh) continue;
        if (!it->layout) {
            unknown++;
            continue;
        }
        while (k < n && g[k].page != it->page) k++;
        if (k == n) {
            Group x = {it->page, 0, 0, it->id, 1e30f};
            K_PUSH(g, n, cap, x);
        }
        if (it->tool == NOTE) g[k].notes++, all[notes++] = it;
        else g[k].strokes++;
        float y = top_of(it);
        if (y < g[k].y) g[k].y = y, g[k].first = it->id;
    }
    qsort(g, (size_t)n, sizeof(Group), cmp_group);
    qsort(all, (size_t)notes, sizeof(Item *), cmp_item);
    if (!n && !unknown) ui->muted(c, tr("Nothing here yet. Take the pen to draw on the page, or mark an area to write a note on it. It stays until you delete it.",
                                        "Aún no hay nada. Coge el lápiz para dibujar en la página, o marca una zona para escribir una nota sobre ella. Se queda hasta que lo elimines."));
    for (int i = 0, k = 0; i < n; i++) {
        snprintf(s, sizeof(s), in_chapters ? tr("Chapter %d##page", "Capítulo %d##page") : tr("Page %d##page", "Página %d##page"), g[i].page + 1);
        amount(detail, sizeof(detail), g[i].strokes, g[i].notes);
        ui->group_begin(c);
        ui->row_begin(c, wide, 2);
        if (ui->list_item(c, s, detail, 0)) go = g[i].first;
        snprintf(label, sizeof(label), "clear%d", g[i].page);
        if (ui->icon_button(c, label, I_TRASH, in_chapters ? tr("Delete all in this chapter", "Eliminar todo en este capítulo") : tr("Delete all on this page", "Eliminar todo en esta página"), 0)) clear = g[i].page;
        ui->row_end(c);
        for (; k < notes && all[k]->page == g[i].page; k++) {
            const Item *it = all[k];
            one_line(s, sizeof(s), it->title && *it->title ? it->title : it->text && *it->text ? it->text : tr("Empty note", "Nota vacía"));
            snprintf(label, sizeof(label), "%s##%u", s, it->id);
            one_line(detail, sizeof(detail), it->title && *it->title ? it->text : "");
            ui->row_begin(c, wide, 2);
            if (ui->list_item(c, label, detail, it->id == ed.id)) go = it->id;
            snprintf(label, sizeof(label), "del%u", it->id);
            if (ui->icon_button(c, label, I_TRASH, tr("Delete", "Eliminar"), 0)) remove = it->id;
            ui->row_end(c);
        }
        ui->group_end(c);
    }
    k_free(g);
    k_free(all);
    if (unknown) ui->muted(c, tr("Looking for the place of the rest…", "Buscando el lugar del resto…"));
    if (clear >= 0) clear_page(clear, 1);
    if (remove) items_remove(&remove, 1);
    Item *it = item_find(go);
    if (it) {
        hidden = 0;
        app->document_open_at(app->ctx, doc.path, &it->at);
        if (it->tool == NOTE) editor_open(it);
    }
}

/* ---- */

void panel_start(void) {
    char key[16], s[64];
    const RidaView v[] = {
        {"tools", "", RIDA_VIEW_FLOATING, I_PEN, tools_view, NULL},
        {"editor", "", RIDA_VIEW_FLOATING, I_NOTE, editor_view, NULL},
        {"side", tr("Drawings", "Dibujos"), RIDA_VIEW_SIDEBAR, I_PEN, side_view, NULL},
    };
    for (int i = 0; i < K_COUNT(v); i++) app->add_view(app->ctx, &v[i]);
    app->set_command_icon(app->ctx, "draw", I_PEN);
    partial = app->setting_get(app->ctx, "partial", s, sizeof(s)) > 0 && s[0] == '1';
    for (int i = 0; i < TOOLS; i++) {
        snprintf(key, sizeof(key), "tool.%d", i);
        if (app->setting_get(app->ctx, key, s, sizeof(s)) <= 0) continue;
        const char *p = s;
        int color = (int)k_strtod(p, &p);
        double w = k_strtod(p + (*p == ' '), &p), o = k_strtod(p + (*p == ' '), &p);
        if (color >= 0 && color < COLORS) tools[i].color = color;
        if (w >= 0.5 && w <= 60) tools[i].width = (float)w;
        if (o >= 0.1 && o <= 1) tools[i].opacity = (float)o;
    }
    if (app->setting_get(app->ctx, "tool", s, sizeof(s)) > 0) tool = (Tool)K_CLAMP(atoi(s), 0, TOOLS - 1);
}
