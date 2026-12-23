#include "library/library.h"

#include "addons/extensions.h"
#include "addons/formats.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/inspect.h"
#include "platform/watcher.h"
#include "views/reader.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>

#define MAX_FOLDERS 32
#define MAX_DEPTH 12
#define MAX_ITEMS 50000

typedef struct Scan {
    wchar_t *dirs[MAX_FOLDERS];
    int ndirs;
    LibItem *items;
    int n, cap;
} Scan;

static wchar_t *folders[MAX_FOLDERS];
static int nfolders;
static wchar_t *document_dir;
static LibItem *items;
static int count, scanning, again;
static u64 fingerprint;
static u32 generation;

/* ---- scanning (worker) ---- */

static void scan_dir(Scan *s, const wchar_t *dir, int depth) {
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        if (d.cFileName[0] == L'.' || d.cFileName[0] == L'~') continue; /* "~$x.docx": Word's lock files */
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth >= MAX_DEPTH || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            wchar_t *sub = path_join(dir, d.cFileName);
            scan_dir(s, sub, depth + 1);
            k_free(sub);
            continue;
        }
        char ext[16];
        path_extension(d.cFileName, ext, sizeof(ext));
        if (!format_knows(ext) || s->n >= MAX_ITEMS) continue;
        LibItem it;
        memset(&it, 0, sizeof(it));
        it.path = path_join(dir, d.cFileName);
        it.size = (u64)d.nFileSizeHigh << 32 | d.nFileSizeLow;
        it.modified = (u64)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
        it.name = k_wide_to_utf8(d.cFileName);
        *strrchr(it.name, '.') = 0;
        memcpy(it.ext, ext, sizeof(ext));
        it.key = k_hash(it.path, wcslen(it.path) * sizeof(wchar_t), it.size ^ it.modified);
        K_PUSH(s->items, s->n, s->cap, it);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

static int by_path(const void *a, const void *b) { return wcscmp(((const LibItem *)a)->path, ((const LibItem *)b)->path); }

static void scan_work(void *arg) {
    Scan *s = arg;
    for (int i = 0; i < s->ndirs; i++) scan_dir(s, s->dirs[i], 0);
    if (!s->n) return;
    qsort(s->items, (size_t)s->n, sizeof(LibItem), by_path);
    int n = 0; /* one folder may contain another: drop repeated paths */
    for (int i = 0; i < s->n; i++) {
        if (n && !wcscmp(s->items[n - 1].path, s->items[i].path)) {
            k_free(s->items[i].path);
            k_free(s->items[i].name);
        } else {
            s->items[n++] = s->items[i];
        }
    }
    s->n = n;
}

static void free_items(LibItem *v, int n) {
    for (int i = 0; i < n; i++) {
        k_free(v[i].path);
        k_free(v[i].name);
    }
    k_free(v);
}

static void scan_done(void *arg) {
    Scan *s = arg;
    u64 fp = 1;
    int known = books_count();
    wchar_t *open = reader_path() ? path_dup(reader_path()) : NULL;
    Book *reading = open ? book_find(open) : NULL;
    for (int i = 0; i < s->n; i++) {
        LibItem *it = &s->items[i];
        it->book = book_appeared(it->path, it->size, it->modified, known);
        it->book->missing = 0;
        fp = k_hash(&s->items[i].key, sizeof(u64), fp);
    }
    if (reading && wcscmp(reading->path, open)) reader_path_changed(open, reading->path);
    k_free(open);
    free_items(items, count);
    items = s->items;
    count = s->n;
    generation++; /* also when they are the same ones: these are new pointers */
    for (int i = 0; i < s->ndirs; i++) k_free(s->dirs[i]);
    k_free(s);
    scanning = 0;
    if (fp != fingerprint) {
        fingerprint = fp;
        inspect_restart();
        app_log("library: %d documents", count);
        extensions_emit_text(RIDA_EVENT_LIBRARY_CHANGED, NULL);
    }
    if (again) library_rescan();
}

void library_rescan(void) {
    if (scanning) {
        again = 1;
        return;
    }
    again = 0;
    scanning = 1;
    Scan *s = k_alloc(sizeof(*s));
    for (int i = 0; i < nfolders; i++) s->dirs[s->ndirs++] = path_dup(folders[i]);
    job_run(JOB_LATER, scan_work, scan_done, s);
}

u32 library_generation(void) { return generation; }
int library_scanning(void) { return scanning; }
int library_count(void) { return count; }
const LibItem *library_at(int i) { return &items[i]; }

/* ---- folders ---- */

static void changed(void *arg) {
    (void)arg;
    library_rescan();
    reader_check_file();
}

static void watch(void) {
    wchar_t *d[MAX_FOLDERS + 1];
    int rec[MAX_FOLDERS + 1], n = 0;
    for (; n < nfolders; n++) d[n] = folders[n], rec[n] = 1;
    if (document_dir) d[n] = document_dir, rec[n++] = 0;
    watcher_set(d, rec, n);
}

void library_watch_document(const wchar_t *path) {
    k_free(document_dir);
    document_dir = path ? path_parent(path) : NULL;
    watch();
}

static void save_folders(void) {
    KBuf b = {0};
    for (int i = 0; i < nfolders; i++) {
        char *u = k_wide_to_utf8(folders[i]);
        k_buf_fmt(&b, "%s%s", i ? "|" : "", u); /* '|' cannot be in a path */
        k_free(u);
    }
    setting_set("folders", k_buf_cstr(&b));
    k_buf_free(&b);
}

static void add(const wchar_t *dir) {
    for (int i = 0; i < nfolders; i++)
        if (!_wcsicmp(folders[i], dir)) return;
    if (nfolders < MAX_FOLDERS) folders[nfolders++] = path_dup(dir);
}

int library_folder_count(void) { return nfolders; }
const wchar_t *library_folder(int i) { return folders[i]; }

void library_add_folder(const wchar_t *dir) {
    add(dir);
    save_folders();
    watch();
    library_rescan();
}

void library_remove_folder(int i) {
    if (i < 0 || i >= nfolders) return;
    k_free(folders[i]);
    memmove(&folders[i], &folders[i + 1], (size_t)(--nfolders - i) * sizeof(*folders));
    save_folders();
    watch();
    library_rescan();
}

void library_init(void) {
    const char *s = setting("folders", NULL);
    if (s) {
        while (*s) {
            const char *e = strchr(s, '|');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            char *one = k_strndup(s, n);
            wchar_t *w = k_utf8_to_wide(one);
            if (*w) add(w);
            k_free(w);
            k_free(one);
            s += n + (e != NULL);
        }
    } else {
        static const KNOWNFOLDERID *const known[] = {&FOLDERID_Documents, &FOLDERID_Downloads};
        for (int i = 0; i < 2; i++) {
            wchar_t *p = NULL;
            if (SUCCEEDED(SHGetKnownFolderPath(known[i], 0, NULL, &p))) add(p);
            CoTaskMemFree(p);
        }
    }
    watcher_start(changed);
    watch();
    library_rescan();
}
