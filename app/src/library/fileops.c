#include "library/fileops.h"

#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "library/library.h"
#include "ui/ui.h"
#include "views/reader.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Move { wchar_t *from, *to; DWORD error; int renaming; } Move;

int file_name_valid(const char *s) {
    static const char *const reserved[] = {"con", "prn", "aux", "nul"};
    size_t n = strlen(s);
    if (!n || n > 200 || s[0] == ' ' || s[n - 1] == ' ' || s[n - 1] == '.') return 0;
    for (const char *p = s; *p; p++)
        if ((u8)*p < 32 || strchr("\\/:*?\"<>|", *p)) return 0;
    size_t stem = strcspn(s, ".");
    for (int i = 0; i < K_COUNT(reserved); i++)
        if (stem == 3 && !k_strnicmp(s, reserved[i], 3)) return 0;
    if (stem == 4 && (!k_strnicmp(s, "com", 3) || !k_strnicmp(s, "lpt", 3)) && s[3] >= '1' && s[3] <= '9') return 0;
    return 1;
}

static void work(void *arg) {
    Move *m = arg;
    /* without MOVEFILE_REPLACE_EXISTING: what is there stays there. Between
     * drives it copies first and removes the original only once that is safe. */
    for (int i = 0; i < 12; i++) {
        m->error = MoveFileExW(m->from, m->to, MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) ? 0 : GetLastError();
        if (m->error != ERROR_SHARING_VIOLATION && m->error != ERROR_LOCK_VIOLATION) return;
        Sleep(150); /* a cover or a scan may have it open for a moment */
    }
}

static void done(void *arg) {
    Move *m = arg;
    if (!m->error) {
        Book *b = book_find(m->from);
        if (b) book_set_path(b, m->to);
        reader_path_changed(m->from, m->to);
        library_rescan();
        ui_toast(m->renaming ? T(RENAMED) : T(MOVED));
    } else {
        DWORD e = m->error;
        app_log("moving a document failed: error %lu", e);
        ui_toast(e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS ? T(MOVE_EXISTS)
                 : e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION ? T(MOVE_IN_USE)
                 : e == ERROR_ACCESS_DENIED ? T(MOVE_DENIED)
                 : e == ERROR_DISK_FULL ? T(MOVE_FULL)
                 : e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? T(DOCUMENT_GONE) : T(MOVE_FAILED));
    }
    k_free(m->from);
    k_free(m->to);
    k_free(m);
    ui_redraw();
}

static void start(Book *b, wchar_t *to, int renaming) {
    if (!wcscmp(b->path, to)) {
        k_free(to);
        return;
    }
    Move *m = k_alloc(sizeof(*m));
    m->from = path_dup(b->path);
    m->to = to;
    m->renaming = renaming;
    job_run(JOB_NOW, work, done, m);
}

void book_rename(Book *b, const char *name) {
    if (!file_name_valid(name)) {
        ui_toast(T(NAME_INVALID));
        return;
    }
    const wchar_t *dot = wcsrchr(path_file_name(b->path), L'.');
    wchar_t *dir = path_parent(b->path);
    KBuf n = {0};
    char *ext = k_wide_to_utf8(dot ? dot : L"");
    k_buf_fmt(&n, "%s%s", name, ext);
    char *full = k_buf_cstr(&n);
    start(b, path_join_utf8(dir, full), 1);
    k_free(full);
    k_free(ext);
    k_free(dir);
}

void book_move(Book *b, const wchar_t *folder) { start(b, path_join(folder, path_file_name(b->path)), 0); }

static Book **moving;
static int nmoving;

void moving_set(Book *const *v, int n) {
    k_free(moving);
    moving = k_alloc((size_t)K_MAX(n, 1) * sizeof(Book *));
    memcpy(moving, v, (size_t)n * sizeof(Book *));
    nmoving = n;
}

Book *moving_first(void) { return nmoving ? moving[0] : NULL; }

void moving_go(const wchar_t *folder) {
    for (int i = 0; i < nmoving; i++) book_move(moving[i], folder);
    nmoving = 0;
}
