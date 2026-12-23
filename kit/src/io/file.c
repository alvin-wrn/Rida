#include "kit/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct KFile {
    HANDLE h;
    u64 size;
};

KFile *k_file_open(const wchar_t *path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size)) {
        CloseHandle(h);
        return NULL;
    }
    KFile *f = k_alloc(sizeof(*f));
    f->h = h;
    f->size = (u64)size.QuadPart;
    return f;
}

void k_file_close(KFile *f) {
    if (!f) return;
    CloseHandle(f->h);
    k_free(f);
}

u64 k_file_size(const KFile *f) { return f->size; }

size_t k_file_read(KFile *f, u64 offset, void *dst, size_t n) {
    size_t done = 0;
    while (done < n) {
        /* An explicit offset makes ReadFile independent of the shared file
         * pointer, which is what makes concurrent reads safe. */
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        ov.Offset = (DWORD)(offset + done);
        ov.OffsetHigh = (DWORD)((offset + done) >> 32);
        DWORD got = 0, want = (DWORD)K_MIN(n - done, (size_t)1 << 28);
        if (!ReadFile(f->h, (u8 *)dst + done, want, &got, &ov) || !got) break;
        done += got;
    }
    return done;
}

u8 *k_file_load(const wchar_t *path, size_t *size) {
    if (size) *size = 0;
    KFile *f = k_file_open(path);
    if (!f) return NULL;
    u8 *data = f->size < 0x7fffffff ? k_try_alloc((size_t)f->size + 1) : NULL;
    if (data && k_file_read(f, 0, data, (size_t)f->size) != f->size) {
        k_free(data);
        data = NULL;
    }
    if (data && size) *size = (size_t)f->size;
    k_file_close(f);
    return data;
}

int k_file_save(const wchar_t *path, const void *data, size_t n) {
    size_t len = wcslen(path);
    wchar_t *tmp = k_alloc((len + 5) * sizeof(wchar_t));
    memcpy(tmp, path, len * sizeof(wchar_t));
    memcpy(tmp + len, L".tmp", 5 * sizeof(wchar_t));
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok = h != INVALID_HANDLE_VALUE;
    size_t done = 0;
    while (ok && done < n) {
        DWORD put = 0;
        ok = WriteFile(h, (const u8 *)data + done, (DWORD)K_MIN(n - done, (size_t)1 << 28), &put, NULL) && put;
        done += put;
    }
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok && h != INVALID_HANDLE_VALUE) DeleteFileW(tmp);
    k_free(tmp);
    return ok;
}

const u8 *k_file_map(const wchar_t *path, size_t *size) {
    KFile *f = k_file_open(path);
    if (!f) return NULL;
    const u8 *view = NULL;
    HANDLE map = f->size ? CreateFileMappingW(f->h, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
    if (map) {
        view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(map); /* the view keeps the mapping alive */
    }
    if (size) *size = view ? (size_t)f->size : 0;
    k_file_close(f);
    return view;
}
