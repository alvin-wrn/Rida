#include "library/roots.h"

#include "core/paths.h"
#include "core/settings.h"
#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>

#define MAX_ROOTS 48

static SRWLOCK lock = SRWLOCK_INIT; /* the UI thread writes; others only read */
static wchar_t *list[ROOT_KINDS][MAX_ROOTS];
static int n[ROOT_KINDS], whole;
static const char *const keys[ROOT_KINDS] = {"folders", "folders.out"};

int path_inside(const wchar_t *path, const wchar_t *dir) {
    size_t len = wcslen(dir);
    while (len && dir[len - 1] == L'\\') len--;
    return len && !_wcsnicmp(path, dir, len) && (!path[len] || path[len] == L'\\');
}

static int within(RootKind k, const wchar_t *path) {
    int r = 0;
    for (int i = 0; i < n[k] && !r; i++) r = path_inside(path, list[k][i]);
    return r;
}

static int local_drive(wchar_t letter) {
    wchar_t root[4] = {letter, L':', L'\\', 0};
    UINT t = GetDriveTypeW(root);
    return t == DRIVE_FIXED || t == DRIVE_REMOVABLE;
}

int roots_excluded(const wchar_t *path) {
    AcquireSRWLockShared(&lock);
    int r = within(ROOT_OUT, path);
    ReleaseSRWLockShared(&lock);
    return r;
}

int roots_included(const wchar_t *path) {
    AcquireSRWLockShared(&lock);
    int r = within(ROOT_IN, path), all = whole;
    ReleaseSRWLockShared(&lock);
    return r || (all && path[0] && path[1] == L':' && local_drive(path[0]));
}

int roots_count(RootKind k) { return n[k]; }
const wchar_t *roots_at(RootKind k, int i) { return list[k][i]; }
int roots_whole(void) { return whole; }

int roots_find(RootKind k, const wchar_t *dir) {
    for (int i = 0; i < n[k]; i++)
        if (path_inside(dir, list[k][i]) && path_inside(list[k][i], dir)) return i;
    return -1;
}

static void save(RootKind k) {
    KBuf b = {0};
    if (k == ROOT_IN && whole) k_buf_str(&b, "*");
    for (int i = 0; i < n[k]; i++) {
        char *u = k_wide_to_utf8(list[k][i]);
        k_buf_fmt(&b, "%s%s", b.len ? "|" : "", u); /* '|' and '*' cannot be in a path */
        k_free(u);
    }
    setting_set(keys[k], k_buf_cstr(&b));
    k_buf_free(&b);
}

static int add(RootKind k, const wchar_t *dir) {
    if (!*dir || n[k] == MAX_ROOTS || roots_find(k, dir) >= 0) return 0;
    AcquireSRWLockExclusive(&lock);
    list[k][n[k]++] = path_dup(dir);
    ReleaseSRWLockExclusive(&lock);
    return 1;
}

int roots_add(RootKind k, const wchar_t *dir) {
    int r = add(k, dir);
    if (r) save(k);
    return r;
}

void roots_remove(RootKind k, int i) {
    if (i < 0 || i >= n[k]) return;
    AcquireSRWLockExclusive(&lock);
    k_free(list[k][i]);
    memmove(&list[k][i], &list[k][i + 1], (size_t)(--n[k] - i) * sizeof(list[k][0]));
    ReleaseSRWLockExclusive(&lock);
    save(k);
}

static void add_known(RootKind k, const KNOWNFOLDERID *id) {
    wchar_t *p = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, NULL, &p))) add(k, p);
    CoTaskMemFree(p);
}

void roots_set_whole(int on) {
    AcquireSRWLockExclusive(&lock);
    whole = on;
    ReleaseSRWLockExclusive(&lock);
    if (on && !setting("folders.system", NULL)) {
        add_known(ROOT_OUT, &FOLDERID_Windows);
        add_known(ROOT_OUT, &FOLDERID_ProgramFiles);
        add_known(ROOT_OUT, &FOLDERID_ProgramFilesX86);
        setting_set("folders.system", "1"); /* once: the reader may take them off */
        save(ROOT_OUT);
    }
    save(ROOT_IN);
}

void roots_load(void) {
    for (int k = 0; k < ROOT_KINDS; k++) {
        const char *s = setting(keys[k], NULL);
        if (!s && k == ROOT_IN) {
            add_known(ROOT_IN, &FOLDERID_Documents);
            add_known(ROOT_IN, &FOLDERID_Downloads);
        }
        while (s && *s) {
            size_t len = strcspn(s, "|");
            char *one = k_strndup(s, len);
            wchar_t *w = k_utf8_to_wide(one);
            if (!strcmp(one, "*")) whole = 1;
            else add((RootKind)k, w);
            k_free(w);
            k_free(one);
            s += len + (s[len] != 0);
        }
    }
}

int roots_starts(wchar_t **out, int max) {
    int c = 0;
    for (int d = 0; whole && d < 26 && c < max; d++) {
        wchar_t root[4] = {(wchar_t)(L'A' + d), L':', L'\\', 0};
        if (GetLogicalDrives() >> d & 1 && local_drive(root[0])) out[c++] = path_dup(root);
    }
    for (int i = 0; i < n[ROOT_IN] && c < max; i++) {
        int inside = 0;
        for (int j = 0; j < c && !inside; j++) inside = path_inside(list[ROOT_IN][i], out[j]);
        for (int j = i + 1; j < n[ROOT_IN] && !inside; j++) inside = path_inside(list[ROOT_IN][i], list[ROOT_IN][j]);
        if (!inside) out[c++] = path_dup(list[ROOT_IN][i]);
    }
    return c;
}
