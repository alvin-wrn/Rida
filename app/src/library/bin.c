#include "library/bin.h"

#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/library.h"
#include "platform/window.h"
#include "ui/ui.h"
#include "views/reader.h"

#include <objbase.h>
#include <shellapi.h>
#include <stdio.h>

#define DAY 86400u

typedef struct Set { Book **v; int n; DeleteWay way; } Set;

DeleteWay delete_way(void) { return (DeleteWay)K_CLAMP((int)setting_num("delete.way", DELETE_TRASH), 0, DELETE_WAYS - 1); }
void delete_way_set(DeleteWay w) { setting_set_num("delete.way", w); }
int trash_days(void) { return K_CLAMP((int)setting_num("trash.days", 0), 0, 3650); }
void trash_days_set(int days) { setting_set_num("trash.days", days); }

static Set *set_new(Book *const *v, int n, DeleteWay way) {
    Set *s = k_alloc(sizeof(*s));
    s->v = k_alloc((size_t)K_MAX(n, 1) * sizeof(Book *));
    memcpy(s->v, v, (size_t)n * sizeof(Book *));
    s->n = n;
    s->way = way;
    return s;
}

static void set_free(Set *s) {
    k_free(s->v);
    k_free(s);
}

static const char *counted(char *buf, size_t size, const char *one, const char *many, int n) {
    char s[16];
    snprintf(s, sizeof(s), "%d", n);
    return n == 1 ? one : tr_fill(buf, size, many, s, NULL);
}

/* ---- the files ---- */

typedef struct File { Book *b; wchar_t *path; int gone; DWORD error; } File;
typedef struct Work { File *v; int n; HWND owner; DeleteWay way; int quiet; } Work;

static int there(const wchar_t *path) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;
    DWORD e = GetLastError(); /* a drive that is not connected says nothing about the file */
    return e != ERROR_FILE_NOT_FOUND && !(e == ERROR_PATH_NOT_FOUND && GetDriveTypeW((wchar_t[]){path[0], L':', L'\\', 0}) > DRIVE_NO_ROOT_DIR);
}

static void to_windows(const Work *w, File *f) {
    size_t n = wcslen(f->path);
    wchar_t *from = k_alloc((n + 2) * sizeof(wchar_t)); /* a list, ended by an empty one */
    memcpy(from, f->path, n * sizeof(wchar_t));
    from[n] = from[n + 1] = 0;
    /* where there is no recycle bin Windows asks before deleting for good */
    SHFILEOPSTRUCTW op = {w->owner, FO_DELETE, from, NULL, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_NOERRORUI | FOF_SILENT, FALSE, NULL, NULL};
    f->error = (DWORD)SHFileOperationW(&op);
    k_free(from);
}

static void work(void *arg) {
    Work *w = arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    for (int i = 0; i < w->n; i++) {
        File *f = &w->v[i];
        for (int k = 0; k < 12 && there(f->path); k++) {
            f->error = 0;
            if (w->way == DELETE_WINDOWS) to_windows(w, f);
            else if (!DeleteFileW(f->path)) f->error = GetLastError();
            if (w->way == DELETE_WINDOWS || (f->error != ERROR_SHARING_VIOLATION && f->error != ERROR_LOCK_VIOLATION)) break;
            Sleep(150); /* a cover or a scan may have it open for a moment */
        }
        f->gone = !there(f->path);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

static void done(void *arg) {
    Work *w = arg;
    char s[200];
    int gone = 0;
    for (int i = 0; i < w->n; i++) {
        File *f = &w->v[i];
        if (f->gone) f->b->trashed = 0, f->b->deleted = 1, gone++;
        else app_log("a document could not be deleted: error %lu", f->error);
        k_free(f->path);
    }
    books_changed();
    library_rescan();
    if (gone < w->n) ui_toast(counted(s, sizeof(s), T(DELETE_FAILED_ONE), T(DELETE_FAILED), w->n - gone));
    else if (!w->quiet) ui_toast(w->way == DELETE_WINDOWS ? counted(s, sizeof(s), T(TO_WINDOWS_ONE), T(TO_WINDOWS), gone) : counted(s, sizeof(s), T(DELETED_ONE), T(DELETED), gone));
    app_log("deleted %d of %d documents", gone, w->n);
    k_free(w->v);
    k_free(w);
    ui_redraw();
}

static void let_go(const Book *b) {
    const wchar_t *open = reader_path();
    if (open && !_wcsicmp(open, b->path)) reader_close();
}

static void run(Book *const *v, int n, DeleteWay way, int quiet) {
    if (!n) return;
    Work *w = k_alloc(sizeof(*w));
    w->v = k_alloc((size_t)n * sizeof(File));
    w->n = n;
    w->way = way;
    w->quiet = quiet;
    w->owner = window_handle();
    for (int i = 0; i < n; i++) {
        let_go(v[i]);
        w->v[i].b = v[i];
        w->v[i].path = path_dup(v[i]->path);
    }
    job_run(JOB_NOW, work, done, w);
}

/* ---- what the reader asks for ---- */

static void agreed(const char *none, void *user) {
    Set *s = user;
    (void)none;
    run(s->v, s->n, s->way, 0);
    set_free(s);
}

static void confirm(Set *s) {
    char title[200], name[300], q[400];
    if (s->n == 1) book_title(s->v[0], name, sizeof(name)), tr_fill(q, sizeof(q), T(DELETE_ASK_ONE), name, NULL);
    else snprintf(name, sizeof(name), "%d", s->n), tr_fill(q, sizeof(q), T(DELETE_ASK), name, NULL);
    k_strlcpy(title, q, sizeof(title));
    int forever = s->way == DELETE_FOREVER;
    ui_ask(title, forever ? T(DELETE_FOREVER_HINT) : T(DELETE_WINDOWS_HINT), forever ? T(DELETE_FOREVER_YES) : T(DELETE_IT), 1, agreed, s);
}

static Set *last; /* put in the trash, to bring them back at once */

static void undo(void *user) {
    (void)user;
    if (last) books_restore(last->v, last->n);
}

void books_delete(Book *const *v, int n) {
    char s[200];
    DeleteWay way = delete_way();
    if (!n) return;
    if (way != DELETE_TRASH) {
        confirm(set_new(v, n, way));
        return;
    }
    if (last) set_free(last);
    last = set_new(v, n, way);
    for (int i = 0; i < n; i++) let_go(v[i]), v[i]->trashed = time_now();
    books_changed();
    ui_toast_offer(counted(s, sizeof(s), T(TRASHED_ONE), T(TRASHED), n), T(UNDO), undo, NULL);
}

void books_restore(Book *const *v, int n) {
    for (int i = 0; i < n; i++) v[i]->trashed = 0;
    books_changed();
    ui_redraw();
}

void books_erase(Book *const *v, int n) {
    if (n) confirm(set_new(v, n, DELETE_FOREVER));
}

static int collect(Book ***out, u64 before) {
    Book **v = NULL;
    int n = 0, cap = 0;
    for (int i = 0; i < books_count(); i++) {
        Book *b = books_at(i);
        if (b->trashed && b->path[0] && b->trashed <= before) K_PUSH(v, n, cap, b);
    }
    *out = v;
    return n;
}

int trash_count(void) {
    static u32 seen;
    static int n;
    if (seen != books_version()) {
        seen = books_version();
        n = 0;
        for (int i = 0; i < books_count(); i++) n += books_at(i)->trashed && books_at(i)->path[0];
    }
    return n;
}

void trash_empty(void) {
    Book **v;
    int n = collect(&v, ~(u64)0);
    books_erase(v, n);
    k_free(v);
}

void trash_step(void) {
    static double next;
    Book **v;
    if (ui.time < next) return;
    next = ui.time + 3600;
    if (!trash_days() || !trash_count()) return;
    int n = collect(&v, time_now() - (u64)trash_days() * DAY);
    if (n) app_log("%d documents have been in the trash for %d days", n, trash_days());
    run(v, n, DELETE_FOREVER, 1);
    k_free(v);
}
