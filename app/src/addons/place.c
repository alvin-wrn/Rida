#include "addons/place.h"

#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/roots.h"
#include "ui/ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEEPEST 6
#define MOST_FOLDERS 4000 /* in case somebody chooses a folder with everything they have */

#define MANIFEST L"plugin.json"
#define REMOVED L"plugin.removed"
#define SIGNATURE L"installed.txt" /* the files the app wrote, one in each line */

static int changing;

/* ---- the folder ---- */

static int is_dir(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int has(const wchar_t *dir, const wchar_t *name) {
    wchar_t *p = path_join(dir, name);
    int r = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
    k_free(p);
    return r;
}

static wchar_t *usual(void) { return path_join(path_data_dir(), L"addons"); }
int place_is_usual(void) { return !setting("addons.folder", NULL); }

static wchar_t *picked(void) {
    const char *s = setting("addons.folder", NULL);
    return s ? k_utf8_to_wide(s) : NULL;
}

int place_missing(void) {
    wchar_t *p = picked();
    int r = p && !is_dir(p);
    k_free(p);
    return r;
}

wchar_t *place_root(void) {
    wchar_t *p = picked();
    if (p && is_dir(p)) return p;
    k_free(p);
    return usual();
}

/* ---- looking for add-ons ---- */

typedef struct Scan {
    void (*fn)(const wchar_t *, void *);
    void *user;
    int folders;
} Scan;

static void scan(Scan *s, const wchar_t *dir, int depth) {
    if (has(dir, MANIFEST)) {
        s->fn(dir, s->user);
        return;
    }
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            d.cFileName[0] == L'.' || depth == DEEPEST || s->folders >= MOST_FOLDERS)
            continue;
        s->folders++;
        wchar_t *p = path_join(dir, d.cFileName);
        scan(s, p, depth + 1);
        k_free(p);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

void place_scan(const wchar_t *dir, void (*fn)(const wchar_t *, void *), void *user) {
    Scan s = {fn, user, 0};
    scan(&s, dir, 0);
}

/* ---- what is left behind ---- */

void place_sign(const wchar_t *dir, const Addon *a) {
    KBuf b = {0};
    for (int i = 0; i < a->nfiles; i++) k_buf_fmt(&b, "%s\n", a->files[i].path);
    wchar_t *p = path_join(dir, SIGNATURE);
    k_file_save(p, b.data, b.len);
    k_free(p);
    k_buf_free(&b);
    p = path_join(dir, REMOVED); /* it was removed and is back */
    DeleteFileW(p);
    k_free(p);
}

void place_discard(const wchar_t *dir) {
    wchar_t *from = path_join(dir, MANIFEST), *to = path_join(dir, REMOVED);
    if (!MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)) app_log("an add-on could not be taken away (%lu)", GetLastError());
    k_free(from);
    k_free(to);
}

/* Empty folders up to the root, which stays. */
static void prune(const wchar_t *dir, const wchar_t *root) {
    wchar_t *p = path_dup(dir);
    while (p && wcslen(p) > wcslen(root) && path_inside(p, root) && RemoveDirectoryW(p)) {
        wchar_t *up = path_parent(p);
        k_free(p);
        p = up;
    }
    k_free(p);
}

static void clean_one(const wchar_t *dir, const wchar_t *root) {
    size_t n;
    wchar_t *list = path_join(dir, SIGNATURE), *mark = path_join(dir, REMOVED);
    u8 *d = k_file_load(list, &n);
    if (d) {
        int left = 0;
        for (char *s = (char *)d, *e; *s; s = e) {
            e = s + strcspn(s, "\r\n");
            if (*e) *e++ = 0;
            if (!*s || strstr(s, "..") || strchr(s, ':') || *s == '/' || *s == '\\') continue;
            wchar_t *p = path_join_utf8(dir, s);
            if (!DeleteFileW(p) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) left = 1;
            wchar_t *up = path_parent(p);
            if (up && wcslen(up) > wcslen(dir)) prune(up, dir);
            k_free(up);
            k_free(p);
        }
        if (!left) {
            DeleteFileW(mark);
            DeleteFileW(list);
            prune(dir, root);
        }
        k_free(d);
    } else if (path_inside(dir, path_data_dir())) { /* installed before there were lists: the folder is ours */
        path_remove_tree(dir);
        wchar_t *up = path_parent(dir);
        if (up) prune(up, root);
        k_free(up);
    } /* else somebody put it there by hand, and there it stays */
    k_free(list);
    k_free(mark);
}

static void clean(const wchar_t *dir, const wchar_t *root, int depth, int *folders) {
    if (has(dir, MANIFEST)) return;
    if (has(dir, REMOVED)) {
        clean_one(dir, root);
        return;
    }
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || d.cFileName[0] == L'.' || depth == DEEPEST ||
            ++*folders > MOST_FOLDERS)
            continue;
        wchar_t *p = path_join(dir, d.cFileName);
        clean(p, root, depth + 1, folders);
        k_free(p);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

void place_clean(void) {
    int folders = 0;
    wchar_t *root = place_root();
    clean(root, root, 0, &folders);
    k_free(root);
}

/* ---- moving to another folder ---- */

typedef struct Change {
    wchar_t *to;        /* NULL = the usual one */
    wchar_t **from;     /* folders of what is installed */
    char **rel;         /* where each goes, inside the new one */
    int n, ok;
} Change;

static void found(const wchar_t *dir, void *user) { (void)dir, *(int *)user = 1; }

static int is_empty(const wchar_t *dir) {
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    int empty = 1;
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return 1;
    do empty &= !wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..");
    while (empty && FindNextFileW(h, &d));
    FindClose(h);
    return empty;
}

static int can_write(const wchar_t *dir) {
    wchar_t *p = path_join(dir, L"rida.try");
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    k_free(p);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}

static int copy_tree(const wchar_t *from, const wchar_t *to, int depth) {
    wchar_t *pat = path_join(from, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    int ok = path_make_dirs(to);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..") || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        wchar_t *a = path_join(from, d.cFileName), *b = path_join(to, d.cFileName);
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) ok &= CopyFileW(a, b, TRUE) || GetLastError() == ERROR_FILE_EXISTS;
        else if (depth < DEEPEST) ok &= copy_tree(a, b, depth + 1);
        k_free(a);
        k_free(b);
    } while (ok && FindNextFileW(h, &d));
    FindClose(h);
    return ok;
}

static void change_work(void *arg) {
    Change *c = arg;
    int known = 0;
    wchar_t *to = c->to ? path_dup(c->to) : usual();
    if (c->to) {
        place_scan(to, found, &known);
        if (!known && !is_empty(to)) { /* it has other things, which are not ours to look through */
            wchar_t *in = path_join(to, L"Rida");
            k_free(to);
            to = in;
        }
    }
    c->ok = path_make_dirs(to) && can_write(to);
    for (int i = 0; c->ok && i < c->n; i++) {
        wchar_t *p = path_join_utf8(to, c->rel[i]);
        if (!has(p, MANIFEST)) c->ok = copy_tree(c->from[i], p, 0);
        k_free(p);
    }
    if (c->to) k_free(c->to), c->to = to;
    else k_free(to);
}

static void change_done(void *arg) {
    Change *c = arg;
    changing = 0;
    if (c->ok) {
        char *u = c->to ? k_wide_to_utf8(c->to) : NULL;
        setting_set("addons.folder", u);
        settings_save();
        k_free(u);
        addons_reload();
    } else {
        ui_toast(T(PLACE_FAILED));
    }
    app_log("folder of add-ons: %s", c->ok ? "changed" : "could not be changed");
    for (int i = 0; i < c->n; i++) k_free(c->from[i]), k_free(c->rel[i]);
    k_free(c->from);
    k_free(c->rel);
    k_free(c->to);
    k_free(c);
    ui_redraw();
}

void place_change(const wchar_t *folder) {
    if (changing || catalog_busy()) return;
    wchar_t *now = place_root();
    int same = folder ? !_wcsicmp(now, folder) && !place_is_usual() : place_is_usual();
    k_free(now);
    if (same) return;
    Change *c = k_alloc(sizeof(*c));
    c->to = folder ? path_dup(folder) : NULL;
    c->n = addons_count();
    c->from = k_alloc((size_t)(c->n + 1) * sizeof(*c->from));
    c->rel = k_alloc((size_t)(c->n + 1) * sizeof(*c->rel));
    for (int i = 0; i < c->n; i++) {
        KBuf b = {0};
        const Addon *a = addons_at(i);
        c->from[i] = addon_dir(a);
        k_buf_fmt(&b, "%ss/%s/%s", addon_kind_id(a->kind), a->id, a->version);
        c->rel[i] = k_strdup(k_buf_cstr(&b));
        k_buf_free(&b);
    }
    changing = 1;
    job_run(JOB_NOW, change_work, change_done, c);
}

int place_changing(void) { return changing; }
