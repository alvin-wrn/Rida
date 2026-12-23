#include "core/log.h"

#include "core/paths.h"
#include "kit/base.h"

#include <stdarg.h>
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static SRWLOCK lock = SRWLOCK_INIT;
static HANDLE file;

void app_log(const char *fmt, ...) {
    char line[1024];
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf(line, sizeof(line), "%02d:%02d:%02d.%03d  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof(line) - (size_t)n - 2, fmt, ap);
    va_end(ap);
    strcat(line, "\n");
    AcquireSRWLockExclusive(&lock);
    if (!file && path_data_dir()[0]) {
        /* one log per run is enough to look into a problem */
        wchar_t *p = path_join(path_data_dir(), L"rida.log");
        file = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
        k_free(p);
    }
    DWORD put;
    if (file && file != INVALID_HANDLE_VALUE) WriteFile(file, line, (DWORD)strlen(line), &put, NULL);
    ReleaseSRWLockExclusive(&lock);
}
