/* Draw: freehand strokes, shapes and notes over the pages of any document. */
#include "draw.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

const RidaApp *app;

const char *tr(const char *en, const char *es) { return strcmp(app->language(app->ctx), "es") ? en : es; }

double app_time(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (double)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000 - 11644473600ull);
}

static void toggle(void *user) { (void)user, canvas_mode(!drawing); }
static void annotate(void *user) { (void)user, canvas_tool(NOTE), canvas_mode(1); }
static void show(void *user) { (void)user, app->show_view(app->ctx, "side"); }

static void add_everything(void) {
    const RidaCommand c[] = {
        {"draw", tr("Draw on the page (Ctrl+Shift+D)", "Dibujar en la p\xC3\xA1gina (Ctrl+Shift+D)"), RIDA_PLACE_READER, 'D', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, toggle, NULL},
        {"annotate", "", 0, 'A', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, annotate, NULL},
        {"show", "", 0, 'E', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, show, NULL},
    };
    for (int i = 0; i < K_COUNT(c); i++) app->add_command(app->ctx, &c[i]);
    panel_start();
}

static void open(void) {
    const wchar_t *path = app->document_path(app->ctx);
    canvas_reset();
    if (path) store_open(path);
}

static int load(const RidaApp *a) {
    if (!RIDA_HAS(a, data_dir)) {
        a->notify(a->ctx, "Draw needs a newer version of the reader");
        return 0;
    }
    app = a;
    add_everything();
    canvas_start();
    open(); /* it may have been installed with a document open */
    return 1;
}

static void close(void) {
    editor_close();
    store_close();
    canvas_reset();
}

static int key(int vk, int mods) {
    static const char keys[TOOLS + 1] = "PHLAROEN";
    if (!drawing || editor_item()) return 0;
    if (vk == 'Z' && mods == RIDA_MOD_CTRL) return undo_step(0), 1;
    if ((vk == 'Y' && mods == RIDA_MOD_CTRL) || (vk == 'Z' && mods == (RIDA_MOD_CTRL | RIDA_MOD_SHIFT))) return undo_step(1), 1;
    const char *t = mods ? NULL : vk > ' ' && vk < 128 ? strchr(keys, vk) : NULL;
    if (t) canvas_tool((Tool)(t - keys));
    return t != NULL;
}

static int event(const RidaEvent *e) {
    switch (e->type) {
    case RIDA_EVENT_DOCUMENT_OPENED:
    case RIDA_EVENT_DOCUMENT_CHANGED: open(); break;
    case RIDA_EVENT_DOCUMENT_CLOSED: close(); break;
    case RIDA_EVENT_DOCUMENT_MOVED: {
        wchar_t *from = k_utf8_to_wide(e->text);
        int is_open = doc.path && !_wcsicmp(doc.path, from);
        if (is_open) close();
        store_moved(from, e->path);
        if (is_open) store_open(e->path);
        k_free(from);
        break;
    }
    case RIDA_EVENT_APP_CLOSING: editor_close(); break;
    case RIDA_EVENT_VIEW_CLOSED:
        if (!strcmp(e->text, "editor")) editor_close();
        else if (!strcmp(e->text, "tools")) canvas_mode(0);
        break;
    case RIDA_EVENT_KEY: return key(e->key, e->modifiers);
    case RIDA_EVENT_LANGUAGE_CHANGED: add_everything(); break;
    default: break;
    }
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t host_abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "draw", "1.0.0", load, close, event};
    return host_abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
