/* Reading folders for the file browser. */
#include "addons/formats.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "library/roots.h"
#include "library/shelf.h"
#include "views/browser_state.h"

#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_FOUND 500
#define MAX_DEPTH 24

static volatile LONG newest; /* serial of the last request: older ones give up */

static int wanted(BrowseMode m, const char *ext) {
    if (m == BROWSE_FONT) return !strcmp(ext, "ttf") || !strcmp(ext, "otf");
    return format_knows(ext); /* when choosing a folder, to see what it has */
}

static Entry *push(Listing *l, EntryKind kind, const wchar_t *path, const char *name) {
    Entry e;
    memset(&e, 0, sizeof(e));
    e.kind = kind;
    e.name = k_strdup(name);
    e.path = path_dup(path);
    K_PUSH(l->v, l->n, l->cap, e);
    return &l->v[l->n - 1];
}

static void list_places(Listing *l) {
    static const KNOWNFOLDERID *const known[] = {&FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads};
    for (int i = 0; i < K_COUNT(known); i++) {
        wchar_t *p = NULL;
        SHFILEINFOW info;
        if (SUCCEEDED(SHGetKnownFolderPath(known[i], 0, NULL, &p))) {
            /* the name people see: "Documentos", not "Documents" */
            int ok = SHGetFileInfoW(p, 0, &info, sizeof(info), SHGFI_DISPLAYNAME) != 0;
            char *u = k_wide_to_utf8(ok ? info.szDisplayName : path_file_name(p));
            push(l, ENTRY_PLACE, p, u);
            k_free(u);
        }
        CoTaskMemFree(p);
    }
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(mask >> i & 1)) continue;
        wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0}, label[64] = L"";
        char name[220];
        ULARGE_INTEGER total, left;
        GetVolumeInformationW(root, label, 64, NULL, NULL, NULL, NULL, 0);
        char *u = k_wide_to_utf8(label);
        snprintf(name, sizeof(name), "%c:  %s", 'A' + i, u);
        k_free(u);
        Entry *e = push(l, ENTRY_DRIVE, root, name);
        if (GetDiskFreeSpaceExW(root, NULL, &total, &left) && total.QuadPart) {
            e->size = total.QuadPart;
            e->used = 1 - (double)left.QuadPart / (double)total.QuadPart;
        }
    }
}

static int stale(const Listing *l) { return newest != l->serial; }

static int read_dir(Listing *l, const wchar_t *dir, int depth) {
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    k_free(pat);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        char ext[16];
        int folder = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        int link = (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 & 0x20000000);
        if (d.cFileName[0] == L'.' || (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
        path_extension(d.cFileName, ext, sizeof(ext));
        if (!folder && !wanted(l->mode, ext)) continue;
        wchar_t *p = path_join(dir, d.cFileName);
        char *u = k_wide_to_utf8(d.cFileName);
        if (!l->query[0] || text_contains(u, l->query)) {
            Entry *e = push(l, folder ? ENTRY_FOLDER : ENTRY_FILE, p, u);
            e->size = folder ? 0 : (u64)d.nFileSizeHigh << 32 | d.nFileSizeLow;
            e->modified = (u64)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
            if (depth) {
                const wchar_t *below = dir + wcslen(l->dir);
                e->where = k_wide_to_utf8(*below == L'\\' ? below + 1 : below);
            }
        }
        k_free(u);
        if (l->query[0] && folder && !link && depth < MAX_DEPTH) read_dir(l, p, depth + 1);
        k_free(p);
        l->full = l->query[0] && l->n >= MAX_FOUND;
    } while (!l->full && !stale(l) && FindNextFileW(h, &d));
    FindClose(h);
    return 1;
}

static EntryOrder order_by;
static int backwards;

static int compare(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    int c = 0;
    if ((x->kind == ENTRY_FILE) != (y->kind == ENTRY_FILE)) return x->kind == ENTRY_FILE ? 1 : -1; /* folders first */
    if (order_by == ORDER_DATE) c = (x->modified < y->modified) - (x->modified > y->modified);
    else if (order_by == ORDER_SIZE) c = (x->size < y->size) - (x->size > y->size);
    if (!c) {
        wchar_t *p = k_utf8_to_wide(x->name), *q = k_utf8_to_wide(y->name);
        c = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, p, -1, q, -1, NULL, NULL, 0) - 2; /* 2 before 10, as in the explorer of Windows */
        k_free(p);
        k_free(q);
    }
    return backwards ? -c : c;
}

void listing_sort(Listing *l, EntryOrder order, int reversed) {
    if (!l || !l->dir || l->n < 2) return;
    order_by = order;
    backwards = reversed;
    qsort(l->v, (size_t)l->n, sizeof(Entry), compare);
}

static void work(void *arg) {
    Listing *l = arg;
    if (stale(l)) return;
    if (l->dir) l->failed = !read_dir(l, l->dir, 0);
    else list_places(l);
}

void listing_free(Listing *l) {
    for (int i = 0; l && i < l->n; i++) {
        k_free(l->v[i].name);
        k_free(l->v[i].where);
        k_free(l->v[i].path);
    }
    if (l) k_free(l->v), k_free(l->dir);
    k_free(l);
}

static void done(void *arg) {
    Listing *l = arg;
    if (stale(l)) listing_free(l);
    else browser_listed(l);
}

void listing_ask(const wchar_t *dir, const char *query, BrowseMode mode) {
    Listing *l = k_alloc(sizeof(*l));
    l->dir = dir ? path_dup(dir) : NULL;
    k_strlcpy(l->query, dir ? query : "", sizeof(l->query));
    l->mode = mode;
    l->serial = (int)InterlockedIncrement(&newest);
    job_run(JOB_NOW, work, done, l);
}
