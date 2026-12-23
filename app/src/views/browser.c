/* Our own file browser, to open a document or choose a folder. */
#include "addons/formats.h"
#include "core/fonts.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "library/fileops.h"
#include "library/library.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/views.h"

#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>

#define ROW 42.0f

typedef struct Entry {
    char *name, detail[48];
    wchar_t *path;
    int folder;
} Entry;

typedef struct Listing {
    wchar_t *dir; /* NULL = drives and known folders */
    u32 serial;
    BrowseMode mode;
    Entry *v;
    int n, cap;
} Listing;

static wchar_t *dir;
static Listing *shown;
static u32 serial;
static BrowseMode mode;
static int loading;
static UiScroll scroll;

static int folders_only(void) { return mode == BROWSE_LIBRARY || mode == BROWSE_MOVE; }
static int wanted(BrowseMode m, const char *ext) {
    if (m == BROWSE_FONT) return !strcmp(ext, "ttf") || !strcmp(ext, "otf");
    return m == BROWSE_DOCUMENT && format_knows(ext);
}

static void push(Listing *l, const wchar_t *path, const char *name, int folder) {
    Entry e;
    memset(&e, 0, sizeof(e));
    e.name = k_strdup(name);
    e.path = path_dup(path);
    e.folder = folder;
    K_PUSH(l->v, l->n, l->cap, e);
}

static int order(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if (x->folder != y->folder) return y->folder - x->folder;
    return k_stricmp(x->name, y->name);
}

static void list_places(Listing *l) {
    static const KNOWNFOLDERID *const known[] = {&FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads};
    for (int i = 0; i < K_COUNT(known); i++) {
        wchar_t *p = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(known[i], 0, NULL, &p))) {
            char *u = k_wide_to_utf8(path_file_name(p));
            push(l, p, u, 2);
            k_free(u);
        }
        CoTaskMemFree(p);
    }
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(mask >> i & 1)) continue;
        wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0}, label[64] = L"";
        char name[120];
        GetVolumeInformationW(root, label, 64, NULL, NULL, NULL, NULL, 0);
        char *u = k_wide_to_utf8(label);
        snprintf(name, sizeof(name), "%c:  %s", 'A' + i, u);
        k_free(u);
        push(l, root, name, 3);
    }
}

static void work(void *arg) {
    Listing *l = arg;
    if (!l->dir) {
        list_places(l);
        return;
    }
    wchar_t *pat = path_join(l->dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char ext[16];
        int folder = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (d.cFileName[0] == L'.' || (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
        path_extension(d.cFileName, ext, sizeof(ext));
        if (!folder && !wanted(l->mode, ext)) continue;
        wchar_t *p = path_join(l->dir, d.cFileName);
        char *u = k_wide_to_utf8(d.cFileName);
        push(l, p, u, folder);
        if (!folder) {
            double mb = ((double)d.nFileSizeHigh * 4294967296.0 + d.nFileSizeLow) / 1048576;
            snprintf(l->v[l->n - 1].detail, sizeof(l->v[0].detail), mb < 1 ? "%.0f KB" : "%.1f MB", mb < 1 ? mb * 1024 : mb);
        }
        k_free(u);
        k_free(p);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    if (l->n) qsort(l->v, (size_t)l->n, sizeof(Entry), order);
}

static void free_listing(Listing *l) {
    for (int i = 0; l && i < l->n; i++) {
        k_free(l->v[i].name);
        k_free(l->v[i].path);
    }
    if (l) k_free(l->v), k_free(l->dir);
    k_free(l);
}

static void done(void *arg) {
    Listing *l = arg;
    if (l->serial != serial) {
        free_listing(l);
        return;
    }
    free_listing(shown);
    shown = l;
    loading = 0;
    scroll.y = scroll.target = 0;
}

static void go(const wchar_t *to) {
    wchar_t *copy = to ? path_dup(to) : NULL;
    k_free(dir);
    dir = copy;
    Listing *l = k_alloc(sizeof(*l));
    l->dir = dir ? path_dup(dir) : NULL;
    l->serial = ++serial;
    l->mode = mode;
    loading = 1;
    job_run(JOB_NOW, work, done, l);
}

void browser_start(BrowseMode m) {
    mode = m;
    wchar_t *from = m == BROWSE_MOVE && book_shown() ? path_parent(book_shown()->path) : NULL;
    go(from);
    k_free(from);
}

void browser_draw(R r) {
    r = r_center(r, K_MIN(r.w, 860), r.h);
    R head = r_inset(r_top(&r, 78), 28, 20);
    if (ui_icon_button(ui_id("br.back", 0), r_left(&head, 38), ICON_BACK, T(BACK), 0) || ui_key(VK_BACK, 0)) {
        if (dir) {
            wchar_t *up = path_parent(dir);
            go(up);
            k_free(up);
        } else {
            app_browse_end();
            return;
        }
    }
    r_left(&head, 12);
    if (folders_only() && dir) {
        const char *use = mode == BROWSE_MOVE ? T(MOVE_HERE) : T(BROWSE_USE);
        if (ui_button(ui_id("br.use", 0), r_right(&head, ui_button_width(use)), use, BTN_PRIMARY, 1)) {
            if (mode == BROWSE_MOVE && book_shown()) book_move(book_shown(), dir);
            else library_add_folder(dir);
            app_browse_end();
            return;
        }
        r_right(&head, 12);
    }
    char *where = dir ? k_wide_to_utf8(dir) : NULL;
    ui_text(head, where ? where : folders_only() ? T(BROWSE_FOLDER) : mode == BROWSE_FONT ? T(FONT_INSTALL) : T(BROWSE_FILE), where ? FONT_HEADING : FONT_TITLE, theme.text, UI_LEFT);
    k_free(where);

    if (!shown) return;
    if (!shown->n && !loading) {
        ui_text(r_center(r, r.w, 40), T(BROWSE_EMPTY), FONT_BODY, theme.muted, UI_CENTER);
        return;
    }
    u32 id = ui_id("br.scroll", 0);
    const Entry *open = NULL;
    ui_scroll_begin(id, r, &scroll);
    for (int i = K_MAX((int)(scroll.y / ROW), 0); i < shown->n; i++) {
        const Entry *e = &shown->v[i];
        R row = r_make(r.x + 24, r.y + (float)i * ROW - scroll.y, r.w - 48, ROW - 2);
        float h;
        if (row.y > r.y + r.h) break;
        if (ui_click(ui_id("br.item", i), row, &h)) open = e;
        ui_fill(row, ui_alpha(theme.hover, h), 9);
        R in = r_inset(row, 10, 0);
        ui_icon(r_left(&in, 28), e->folder == 3 ? ICON_DRIVE : e->folder ? ICON_FOLDER : ICON_FILE, 20, e->folder ? theme.accent : theme.muted);
        r_left(&in, 8);
        ui_text(r_right(&in, 80), e->detail, FONT_SMALL, theme.muted, UI_RIGHT);
        ui_text(in, e->name, FONT_BODY, theme.text, UI_LEFT);
    }
    ui_scroll_end(id, r, &scroll, (float)shown->n * ROW + 24);
    if (open && open->folder) {
        go(open->path);
    } else if (open && mode == BROWSE_FONT) {
        font_install(open->path);
        app_browse_end();
    } else if (open) {
        app_open_document(open->path);
    }
}
