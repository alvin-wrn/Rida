/* Notes as Markdown. */
#include "notes.h"

#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>

static void quote(KBuf *b, const char *s) {
    k_buf_str(b, "> ");
    for (; *s; s++) {
        k_buf_byte(b, (u8)*s);
        if (*s == '\n') k_buf_str(b, "> ");
    }
    k_buf_str(b, "\n\n");
}

static void one(KBuf *b, const Note *n, const char *level) {
    char where[200];
    if (*n->title) k_buf_fmt(b, "%s %s\n\n", level, n->title);
    if (*n->quote) quote(b, n->quote);
    if (*n->comment) k_buf_str(b, n->comment), k_buf_str(b, "\n\n");
    note_place(n, where, sizeof(where));
    k_buf_fmt(b, "*%s*\n", where);
}

void export_copy(const Note *n) {
    KBuf b = {0};
    one(&b, n, "##");
    k_buf_fmt(&b, "\n%s%s%s\n", n->doc, *n->author ? ", " : "", n->author);
    char *s = k_buf_cstr(&b);
    app->clipboard_set(app->ctx, s);
    app->notify(app->ctx, tr("Copied", "Copiado"));
    k_free(s);
}

static int cmp(const void *a, const void *b) { /* by document, and in its order */
    const Note *x = *(Note *const *)a, *y = *(Note *const *)b;
    int d = strcmp(x->doc, y->doc);
    if (!d) d = strcmp(x->path, y->path);
    if (!d) d = (y->scope == WHOLE) - (x->scope == WHOLE);
    if (!d) d = x->at.page - y->at.page;
    if (!d) d = x->at.index - y->at.index;
    return d ? d : (x->id > y->id) - (x->id < y->id);
}

static char *markdown(const char *path) {
    KBuf b = {0};
    Note **v = k_alloc((size_t)(count + 1) * sizeof(Note *));
    int n = 0;
    for (int i = 0; i < count; i++)
        if (!notes[i].gone && (!path || !strcmp(notes[i].path, path))) v[n++] = &notes[i];
    qsort(v, (size_t)n, sizeof(Note *), cmp);
    for (int i = 0; i < n; i++) {
        if (!i || strcmp(v[i]->path, v[i - 1]->path)) {
            k_buf_fmt(&b, "%s# %s\n\n", i ? "\n" : "", *v[i]->doc ? v[i]->doc : v[i]->path);
            if (*v[i]->author) k_buf_fmt(&b, "%s\n\n", v[i]->author);
        } else {
            k_buf_str(&b, "\n---\n\n");
        }
        one(&b, v[i], "##");
    }
    k_free(v);
    return k_buf_cstr(&b);
}

/* The dialog of Windows runs its own loop, so it is never opened while a view
 * is being drawn. Its library is only loaded when it is needed. */
static void save_as(void *user) {
    typedef BOOL(WINAPI * Dialog)(OPENFILENAMEW *);
    char *path = user, *text = markdown(path);
    wchar_t file[1024] = L"notes.md";
    HMODULE m = LoadLibraryExW(L"comdlg32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Dialog ask = m ? (Dialog)(void (*)(void))GetProcAddress(m, "GetSaveFileNameW") : NULL;
    OPENFILENAMEW o;
    memset(&o, 0, sizeof(o));
    o.lStructSize = sizeof(o);
    o.hwndOwner = GetActiveWindow();
    o.lpstrFilter = L"Markdown\0*.md\0";
    o.lpstrFile = file;
    o.nMaxFile = K_COUNT(file);
    o.lpstrDefExt = L"md";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (ask && ask(&o)) {
        int ok = k_file_save(file, text, strlen(text));
        app->notify(app->ctx, ok ? tr("Notes exported", "Notas exportadas") : tr("The file could not be written", "No se pudo escribir el archivo"));
    }
    k_free(text);
    k_free(path);
}

void export_file(const char *path) { app->post(app->ctx, save_as, path ? k_strdup(path) : NULL); }
