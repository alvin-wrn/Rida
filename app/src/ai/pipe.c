#include "ai/pipe.h"

#include "core/paths.h"

#include <wchar.h>

void pipe_name(wchar_t *out, size_t n) {
    const wchar_t *dir = path_data_dir();
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    u64 id = k_hash(dir, wcslen(dir) * sizeof(wchar_t), 0);
    swprintf(out, n, L"\\\\.\\pipe\\rida-ai-%lu-%08lx%08lx", session, (unsigned long)(id >> 32), (unsigned long)(id & 0xFFFFFFFFu));
}

static int all(HANDLE h, void *data, size_t n, int writing) {
    u8 *p = data;
    while (n) {
        DWORD did = 0, part = (DWORD)K_MIN(n, 1u << 20);
        if (!(writing ? WriteFile(h, p, part, &did, NULL) : ReadFile(h, p, part, &did, NULL)) || !did) return 0;
        p += did, n -= did;
    }
    return 1;
}

int pipe_write(HANDLE h, const void *data, size_t n) {
    u32 size = (u32)n;
    return n <= PIPE_MOST && all(h, &size, sizeof(size), 1) && all(h, (void *)(uintptr_t)data, n, 1);
}

char *pipe_read(HANDLE h, size_t *n) {
    u32 size;
    if (!all(h, &size, sizeof(size), 0) || size > PIPE_MOST) return NULL;
    char *s = k_try_alloc((size_t)size + 1);
    if (!s) return NULL;
    if (!all(h, s, size, 0)) {
        k_free(s);
        return NULL;
    }
    s[size] = 0;
    *n = size;
    return s;
}
