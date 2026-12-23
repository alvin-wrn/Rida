#include "core/paths.h"

#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>

static wchar_t data_dir[1024], exe_dir[1024];

void paths_init(const wchar_t *override) {
    DWORD n = GetModuleFileNameW(NULL, exe_dir, 1024);
    while (n && exe_dir[n - 1] != L'\\') n--;
    if (n) exe_dir[n - 1] = 0;
    if (override) {
        GetFullPathNameW(override, 1024, data_dir, NULL);
    } else {
        wchar_t *roaming = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_RoamingAppData, 0, NULL, &roaming))) {
            swprintf(data_dir, 1024, L"%ls\\Rida", roaming);
            CoTaskMemFree(roaming);
        }
    }
    path_make_dirs(data_dir);
}

const wchar_t *path_data_dir(void) { return data_dir; }
const wchar_t *path_exe_dir(void) { return exe_dir; }

wchar_t *path_join(const wchar_t *dir, const wchar_t *name) {
    size_t a = wcslen(dir), b = wcslen(name);
    wchar_t *p = k_alloc((a + b + 2) * sizeof(wchar_t));
    memcpy(p, dir, a * sizeof(wchar_t));
    if (a && dir[a - 1] != L'\\') p[a++] = L'\\';
    memcpy(p + a, name, (b + 1) * sizeof(wchar_t));
    for (wchar_t *s = p + a; *s; s++)
        if (*s == L'/') *s = L'\\';
    return p;
}

wchar_t *path_join_utf8(const wchar_t *dir, const char *name) {
    wchar_t *w = k_utf8_to_wide(name), *p = path_join(dir, w);
    k_free(w);
    return p;
}

wchar_t *path_dup(const wchar_t *path) {
    size_t n = (wcslen(path) + 1) * sizeof(wchar_t);
    wchar_t *p = k_alloc(n);
    memcpy(p, path, n);
    return p;
}

wchar_t *path_parent(const wchar_t *path) {
    wchar_t *p = path_dup(path);
    size_t n = wcslen(p);
    if (n && p[n - 1] == L'\\') p[--n] = 0;
    while (n && p[n - 1] != L'\\') n--;
    if (!n) {
        k_free(p);
        return NULL;
    }
    /* keep the slash of "C:\" */
    p[n == 3 && p[1] == L':' ? 3 : n - 1] = 0;
    return p;
}

const wchar_t *path_file_name(const wchar_t *path) {
    const wchar_t *s = wcsrchr(path, L'\\');
    return s ? s + 1 : path;
}

void path_extension(const wchar_t *path, char *out, int size) {
    const wchar_t *name = path_file_name(path), *dot = wcsrchr(name, L'.');
    int n = 0;
    if (dot)
        for (dot++; *dot && n < size - 1; dot++) {
            if (*dot > 126) {
                n = 0;
                break;
            }
            out[n++] = (char)(*dot >= L'A' && *dot <= L'Z' ? *dot + 32 : *dot);
        }
    out[n] = 0;
}

int path_make_dirs(const wchar_t *dir) {
    wchar_t *p = path_dup(dir);
    for (wchar_t *s = p; *s; s++) {
        if (*s != L'\\' || s == p || s[-1] == L':' || s[-1] == L'\\') continue;
        *s = 0;
        CreateDirectoryW(p, NULL);
        *s = L'\\';
    }
    CreateDirectoryW(p, NULL);
    DWORD a = GetFileAttributesW(p);
    k_free(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int path_remove_tree(const wchar_t *dir) {
    size_t n = wcslen(data_dir);
    if (!n || _wcsnicmp(dir, data_dir, n) || dir[n] != L'\\' || !dir[n + 1] || wcsstr(dir, L"..")) return 0;
    wchar_t *pat = path_join(dir, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    k_free(pat);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
            wchar_t *p = path_join(dir, d.cFileName);
            if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(p);
            else if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) path_remove_tree(p);
            else DeleteFileW(p);
            k_free(p);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    return RemoveDirectoryW(dir);
}
