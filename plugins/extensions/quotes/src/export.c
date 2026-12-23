/* Quotes as Markdown, each with where it comes from. */
#include "quotes.h"

#include "kit/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>

static void one(KBuf *b, const Quote *q) {
    char from[700];
    k_buf_str(b, "> ");
    for (const char *s = q->text; *s; s++) {
        k_buf_byte(b, (u8)*s);
        if (*s == '\n') k_buf_str(b, "> ");
    }
    attribution(q, from, sizeof(from), 1);
    k_buf_fmt(b, "\n>\n> \xE2\x80\x94 %s\n", from);
    if (*q->comment) k_buf_str(b, "\n"), k_buf_str(b, q->comment), k_buf_str(b, "\n");
}

void export_copy(const Quote *q) {
    KBuf b = {0};
    char from[700];
    attribution(q, from, sizeof(from), 0);
    k_buf_str(&b, "\xE2\x80\x9C");
    k_buf_str(&b, q->text);
    k_buf_fmt(&b, "\xE2\x80\x9D\n\xE2\x80\x94 %s\n", from);
    char *s = k_buf_cstr(&b);
    app->clipboard_set(app->ctx, s);
    app->notify(app->ctx, tr("Copied", "Copiado"));
    k_free(s);
}

static void section(KBuf *b, const char *name, u32 list) { /* list 0: those in none */
    int n = 0;
    for (int i = 0; i < count; i++) {
        const Quote *q = &quotes[i];
        if (q->gone || (list ? !in_list(q, list) : !unsorted(q))) continue;
        if (!n++) k_buf_fmt(b, "%s# %s\n", b->len ? "\n" : "", name);
        k_buf_str(b, "\n");
        one(b, q);
    }
}

static char *markdown(u32 list) {
    KBuf b = {0};
    for (int i = 0; i < nlists; i++)
        if (!lists[i].gone && (!list || lists[i].id == list)) section(&b, lists[i].name, lists[i].id);
    if (!list) section(&b, tr("In no list", "En ninguna lista"), 0);
    return k_buf_cstr(&b);
}

/* The dialog of Windows runs its own loop, so it is never opened while a view
 * is being drawn. Its library is only loaded when it is needed. */
static void save_as(void *user) {
    typedef BOOL(WINAPI * Dialog)(OPENFILENAMEW *);
    u32 *list = user;
    char *text = markdown(*list);
    wchar_t file[1024];
    wcscpy(file, tr("", "es")[0] ? L"citas.md" : L"quotes.md");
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
        app->notify(app->ctx, ok ? tr("Quotes exported", "Citas exportadas") : tr("The file could not be written", "No se pudo escribir el archivo"));
    }
    k_free(text);
    k_free(list);
}

void export_file(u32 list) {
    u32 *p = k_alloc(sizeof(*p));
    *p = list;
    app->post(app->ctx, save_as, p);
}
