#include "core/crash.h"

#include "core/log.h"
#include "core/paths.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static void place(char *out, size_t size, DWORD64 at) {
    HMODULE m = NULL;
    wchar_t file[600] = L"?";
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(ULONG_PTR)at, &m);
    if (m) GetModuleFileNameW(m, file, 600);
    /* only the name: the folder would tell who the person is */
    snprintf(out, size, "%ls+0x%llx", path_file_name(file), (unsigned long long)(at - (DWORD64)(ULONG_PTR)m));
}

static void (*tell)(void);

void crash_tell(void (*fn)(void)) { tell = fn; }

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
    char s[160];
    CONTEXT c = *e->ContextRecord;
    place(s, sizeof(s), (DWORD64)(ULONG_PTR)e->ExceptionRecord->ExceptionAddress);
    app_log("CRASH 0x%08lx at %s", e->ExceptionRecord->ExceptionCode, s);
    if (tell) tell();
    for (int i = 0; i < 24 && c.Rip; i++) {
        DWORD64 base, frame;
        void *data;
        place(s, sizeof(s), c.Rip);
        app_log("  %s", s);
        RUNTIME_FUNCTION *f = RtlLookupFunctionEntry(c.Rip, &base, NULL);
        if (f) {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, NULL);
        } else { /* a leaf function: the return address is on top */
            c.Rip = *(DWORD64 *)(ULONG_PTR)c.Rsp;
            c.Rsp += 8;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void crash_init(void) { SetUnhandledExceptionFilter(on_crash); }
