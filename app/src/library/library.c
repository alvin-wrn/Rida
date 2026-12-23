#include "library/library.h"

#include "addons/extensions.h"
#include "addons/formats.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/inspect.h"
#include "library/roots.h"
#include "library/walk.h"
#include "kit/io.h"
#include "platform/watcher.h"
#include "ui/ui.h"
#include "views/reader.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define MAX_STARTS 56
#define MAX_ITEMS 50000

typedef struct Scan {
    wchar_t *dirs[MAX_STARTS];
    int ndirs;
    LibItem *items;
    int n, cap;
    long visited;
    double ms;
    int gradual, told; /* first time: what is found is shown as it comes */
    ULONGLONG told_at;
} Scan;

typedef struct Part { LibItem *v; int n; } Part;

static wchar_t *document_dir;
static LibItem *items;
static int count, scanning, again;
static double started;
static u64 fingerprint;
static u32 generation;
static volatile long give_up; /* the folders changed, or we are leaving */

/* ---- scanning (worker) ---- */

static void part_done(void *arg);

static LibItem copy_item(const LibItem *a) {
    LibItem it = *a;
    it.path = path_dup(a->path);
    it.name = k_strdup(a->name);
    return it;
}

static void found(void *user, const FoundFile *f) {
    Scan *s = user;
    LibItem it;
    if (s->n >= MAX_ITEMS) return;
    memset(&it, 0, sizeof(it));
    it.path = path_join(f->dir, f->name);
    it.size = f->size;
    it.modified = f->modified;
    it.cloud = f->cloud;
    it.name = k_wide_to_utf8(f->name);
    *strrchr(it.name, '.') = 0;
    k_strlcpy(it.ext, f->ext, sizeof(it.ext));
    it.key = k_hash(it.path, wcslen(it.path) * sizeof(wchar_t), it.size ^ it.modified);
    K_PUSH(s->items, s->n, s->cap, it);
    if (!s->gradual || GetTickCount64() - s->told_at < 700) return;
    Part *p = k_alloc(sizeof(*p));
    p->n = s->n - s->told;
    p->v = k_alloc((size_t)p->n * sizeof(LibItem));
    for (int i = 0; i < p->n; i++) p->v[i] = copy_item(&s->items[s->told + i]);
    s->told = s->n;
    s->told_at = GetTickCount64();
    ui_post(part_done, p);
}

static int by_path(const void *a, const void *b) { return wcscmp(((const LibItem *)a)->path, ((const LibItem *)b)->path); }

static void scan_work(void *arg) {
    Scan *s = arg;
    ULONGLONG t = GetTickCount64();
    s->visited = walk_documents(s->dirs, s->ndirs, 1, found, s, &give_up);
    if (s->n) qsort(s->items, (size_t)s->n, sizeof(LibItem), by_path);
    s->ms = (double)(GetTickCount64() - t);
}
static void free_items(LibItem *v, int n) {
    for (int i = 0; i < n; i++) {
        k_free(v[i].path);
        k_free(v[i].name);
    }
    k_free(v);
}

static void part_done(void *arg) {
    Part *p = arg;
    if (!count) app_log("library: first results");
    items = k_realloc(items, (size_t)(count + p->n) * sizeof(LibItem));
    for (int i = 0; i < p->n; i++) {
        LibItem *it = &items[count++];
        *it = p->v[i];
        it->book = book_appeared(it->path, it->size, it->modified, books_count());
        it->book->missing = it->book->deleted = 0;
    }
    generation++;
    k_free(p->v);
    k_free(p);
    ui_redraw();
}

/* ---- the list of the last time, to have something to show from the start ---- */

static wchar_t *cache_path(void) { return path_join(path_data_dir(), L"library.txt"); }

typedef struct Save { KBuf b; } Save;

static void save_work(void *arg) {
    Save *s = arg;
    wchar_t *p = cache_path();
    k_file_save(p, s->b.data, s->b.len);
    k_free(p);
    k_buf_free(&s->b);
    k_free(s);
}

static void save_list(void) {
    Save *s = k_alloc(sizeof(*s));
    for (int i = 0; i < count; i++) {
        char *u = k_wide_to_utf8(items[i].path);
        k_buf_fmt(&s->b, "%llu %llu %d %s\n", (unsigned long long)items[i].size, (unsigned long long)items[i].modified, items[i].cloud, u);
        k_free(u);
    }
    job_run(JOB_LATER, save_work, NULL, s);
}

static void load_list(void) {
    size_t n;
    wchar_t *p = cache_path();
    char *d = (char *)k_file_load(p, &n), *line = d;
    int cap = 0;
    k_free(p);
    if (!d) return;
    d = line = k_realloc(d, n + 1);
    d[n] = 0;
    for (char *end; (end = strchr(line, '\n')) != NULL; line = end + 1) {
        LibItem it;
        char *s = line;
        *end = 0;
        memset(&it, 0, sizeof(it));
        it.size = strtoull(s, &s, 10);
        it.modified = strtoull(s, &s, 10);
        it.cloud = (int)strtol(s, &s, 10);
        if (*s++ != ' ') continue;
        it.path = k_utf8_to_wide(s);
        path_extension(it.path, it.ext, sizeof(it.ext));
        it.name = k_wide_to_utf8(path_file_name(it.path));
        char *dot = strrchr(it.name, '.');
        /* the book must be known: this list only says where things were */
        it.book = book_find(it.path);
        if (!dot || !it.book || !format_knows(it.ext) || !roots_included(it.path)) {
            k_free(it.path);
            k_free(it.name);
            continue;
        }
        *dot = 0;
        it.key = k_hash(it.path, wcslen(it.path) * sizeof(wchar_t), it.size ^ it.modified);
        K_PUSH(items, count, cap, it);
    }
    k_free(d);
    generation++;
    app_log("library: %d known from last time", count);
}

static void scan_done(void *arg) {
    Scan *s = arg;
    if (give_up) { /* what it found belongs to other folders */
        give_up = 0;
        free_items(s->items, s->n);
        for (int i = 0; i < s->ndirs; i++) k_free(s->dirs[i]);
        k_free(s);
        scanning = 0;
        library_rescan();
        return;
    }
    u64 fp = 1;
    int known = books_count();
    wchar_t *open = reader_path() ? path_dup(reader_path()) : NULL;
    Book *reading = open ? book_find(open) : NULL;
    for (int i = 0; i < s->n; i++) {
        LibItem *it = &s->items[i];
        it->book = book_appeared(it->path, it->size, it->modified, known);
        it->book->missing = it->book->deleted = 0;
        fp = k_hash(&s->items[i].key, sizeof(u64), fp);
    }
    if (reading && wcscmp(reading->path, open)) reader_path_changed(open, reading->path);
    k_free(open);
    free_items(items, count);
    items = s->items;
    count = s->n;
    generation++; /* also when they are the same ones: these are new pointers */
    watcher_quiet((int)K_CLAMP(s->ms * 8, 400, 120000)); /* the longer it takes, the less often */
    double ms = s->ms;
    long visited = s->visited;
    for (int i = 0; i < s->ndirs; i++) k_free(s->dirs[i]);
    k_free(s);
    scanning = 0;
    if (fp != fingerprint) {
        fingerprint = fp;
        save_list();
        inspect_restart();
        app_log("library: %d documents in %ld folders, %.0f ms", count, visited, ms);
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
    s->gradual = !count;
    s->told_at = GetTickCount64();
    s->ndirs = roots_starts(s->dirs, MAX_STARTS);
    started = ui.time;
    job_run(JOB_LATER, scan_work, scan_done, s);
}

u32 library_generation(void) { return generation; }
int library_scanning(void) { return scanning ? 1 + (ui.time - started > 1) : 0; }
int library_count(void) { return count; }
const LibItem *library_at(int i) { return &items[i]; }

/* ---- folders ---- */

static void changed(void *arg) {
    (void)arg;
    library_rescan();
    reader_check_file();
}

/* A whole drive changes all the time. Only what could be a document, or a
 * folder with some inside, is worth looking again. Runs on the watcher. */
static int matters(const wchar_t *root, const wchar_t *name, int edited) {
    char ext[16];
    for (const wchar_t *p = name; *p; p++) {
        if (p != name && p[-1] != L'\\') continue;
        if (*p == L'.' || *p == L'$' || *p == L'~' || !_wcsnicmp(p, L"AppData\\", 8)) return 0;
    }
    path_extension(name, ext, sizeof(ext));
    int known = format_knows(ext);
    if (!known && (edited || !wcsncmp(name, L"ProgramData\\", 12))) return 0;
    wchar_t *full = path_join(root, name);
    int r = !roots_excluded(full);
    if (r && !known) {
        DWORD a = GetFileAttributesW(full);
        r = a == INVALID_FILE_ATTRIBUTES ? !ext[0] : (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_HIDDEN);
    }
    k_free(full);
    return r;
}

static void watch(void) {
    wchar_t *d[MAX_STARTS + 1];
    int rec[MAX_STARTS + 1], n = roots_starts(d, MAX_STARTS);
    for (int i = 0; i < n; i++) rec[i] = 1;
    if (document_dir) d[n] = path_dup(document_dir), rec[n++] = 0;
    watcher_set(d, rec, n);
    while (n) k_free(d[--n]);
}

void library_watch_document(const wchar_t *path) {
    k_free(document_dir);
    document_dir = path ? path_parent(path) : NULL;
    watch();
}

void library_roots_changed(void) {
    generation++; /* what was excluded disappears at once */
    if (scanning) InterlockedExchange(&give_up, 1);
    watch();
    library_rescan();
    ui_redraw();
}

void library_init(void) {
    roots_load();
    load_list();
    watcher_start(changed, matters);
    watch();
    library_rescan();
}

void library_stop(void) { InterlockedExchange(&give_up, 1); }
