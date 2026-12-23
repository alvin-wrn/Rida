/*
 * How a new version takes the place of the program: with a real program that is
 * running, in a folder of its own among the temporary files.
 */
#include "kit/io.h"
#include "program/release.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static int checks, failed;
#define CHECK(c) (checks++, (c) ? 0 : (failed++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c)))

#define H "0123456789abcdef0123456789abcdef0123456789abcdef0123456789ABCDEF"

static wchar_t dir[MAX_PATH], exe[MAX_PATH];

static const wchar_t *in_dir(const wchar_t *name) {
    static wchar_t p[MAX_PATH];
    swprintf(p, MAX_PATH, L"%ls\\%ls", dir, name);
    return p;
}
static int there(const wchar_t *name) { return GetFileAttributesW(in_dir(name)) != INVALID_FILE_ATTRIBUTES; }

static int parses(const char *text) {
    Release r;
    return release_parse(&r, text, strlen(text));
}

static void reading(void) {
    Release r;
    const char *good = "{\"version\": \"0.3.0\", \"url\": \"https://example.org/Rida.exe\", \"sha256\": \"" H "\"}";
    CHECK(release_parse(&r, good, strlen(good)) && !strcmp(r.version, "0.3.0") && !strcmp(r.url, "https://example.org/Rida.exe") && !strcmp(r.sha256, H));
    CHECK(parses("{\"version\": \"12\", \"url\": \"Rida.exe\", \"sha256\": \"" H "\", \"more\": [1]}"));
    CHECK(!parses(""));
    CHECK(!parses("Not Found"));
    CHECK(!parses("[]"));
    CHECK(!parses("{}"));
    CHECK(!parses("{\"version\": \"0.3.0\", \"url\": \"\", \"sha256\": \"" H "\"}"));
    CHECK(!parses("{\"version\": \"0.3.0\", \"url\": \"x\", \"sha256\": \"abc\"}"));
    CHECK(!parses("{\"version\": \"0.3.0\", \"url\": \"x\", \"sha256\": \"g" H "\"}"));
    CHECK(!parses("{\"version\": 3, \"url\": \"x\", \"sha256\": \"" H "\"}"));
    static const char *const bad[] = {"", ".", "1.", ".1", "1..2", "1.2-beta", "../../x", "1/2", "v1.0", "1.0 ", "1111111111.1111111111.1111111111.1"};
    for (int i = 0; i < K_COUNT(bad); i++) {
        char s[300];
        snprintf(s, sizeof(s), "{\"version\": \"%s\", \"url\": \"x\", \"sha256\": \"" H "\"}", bad[i]);
        CHECK(!parses(s));
    }
}

/* This same program, waiting, as the one that is replaced. */
static HANDLE run(void) {
    wchar_t line[MAX_PATH + 10];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    swprintf(line, MAX_PATH + 10, L"\"%ls\" wait", exe);
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void stop(HANDLE h) {
    TerminateProcess(h, 0);
    WaitForSingleObject(h, 5000);
    CloseHandle(h);
}

static void placing(void) {
    static const char text[] = "MZ the new one", later[] = "MZ one more";
    char hex[65], more[65];
    size_t n;
    k_sha256_hex(text, sizeof(text), hex);
    k_sha256_hex(later, sizeof(later), more);
    CHECK(release_is(hex, text, sizeof(text)) && !release_is(hex, later, sizeof(later)) && !release_is_file(hex, exe) && !release_is_file(hex, in_dir(L"none")));

    HANDLE h = run();
    CHECK(h != NULL);
    if (!h) return;
    CHECK(!DeleteFileW(exe)); /* it is really in use */
    CHECK(release_place(exe, "0.2.0", text, sizeof(text)));
    CHECK(release_is_file(hex, exe) && there(L"R\u012Bd\u0101 1.exe.0.2.0.old") && !there(L"R\u012Bd\u0101 1.exe.new"));
    CHECK(WaitForSingleObject(h, 0) == WAIT_TIMEOUT); /* and has not noticed */

    /* a third one, with the first still running */
    CHECK(release_place(exe, "0.3.0", later, sizeof(later)));
    CHECK(release_is_file(more, exe) && there(L"R\u012Bd\u0101 1.exe.0.3.0.old"));

    /* the name that is needed is that of a file in use: nothing changes */
    CHECK(!release_place(exe, "0.2.0", text, sizeof(text)));
    CHECK(release_is_file(more, exe) && !there(L"R\u012Bd\u0101 1.exe.new"));

    /* what is not ours stays */
    static const wchar_t *const others[] = {L"R\u012Bd\u0101 1.exe.mine.old", L"R\u012Bd\u0101 1.exe.old", L"other.exe.0.2.0.old", L"R\u012Bd\u0101 1.exe.0.2.0.older"};
    for (int i = 0; i < K_COUNT(others); i++) k_file_save(in_dir(others[i]), "x", 1);
    release_clean(exe);
    CHECK(!there(L"R\u012Bd\u0101 1.exe.0.3.0.old") && there(L"R\u012Bd\u0101 1.exe.0.2.0.old")); /* this one is still running */
    stop(h);
    release_clean(exe);
    CHECK(!there(L"R\u012Bd\u0101 1.exe.0.2.0.old") && release_is_file(more, exe));
    for (int i = 0; i < K_COUNT(others); i++) CHECK(there(others[i]) && DeleteFileW(in_dir(others[i])));

    /* the new one cannot be written, or the present one not moved */
    CHECK(!release_place(in_dir(L"no folder\\Rida.exe"), "0.2.0", text, sizeof(text)));
    CreateDirectoryW(in_dir(L"R\u012Bd\u0101 1.exe.new"), NULL);
    CHECK(!release_place(exe, "0.3.0", text, sizeof(text)) && release_is_file(more, exe));
    RemoveDirectoryW(in_dir(L"R\u012Bd\u0101 1.exe.new"));
    HANDLE lock = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(!release_place(exe, "0.3.0", text, sizeof(text)) && !there(L"R\u012Bd\u0101 1.exe.new") && !there(L"R\u012Bd\u0101 1.exe.0.3.0.old"));
    CloseHandle(lock);
    u8 *d = k_file_load(exe, &n);
    CHECK(d && n == sizeof(later));
    k_free(d);
}

int main(int argc, char **argv) {
    wchar_t me[MAX_PATH], temp[MAX_PATH];
    if (argc > 1 && !strcmp(argv[1], "wait")) {
        Sleep(20000);
        return 0;
    }
    reading();
    GetModuleFileNameW(NULL, me, MAX_PATH);
    GetTempPathW(MAX_PATH, temp);
    swprintf(dir, MAX_PATH, L"%lsrida-test-%lu", temp, GetCurrentProcessId());
    CHECK(CreateDirectoryW(dir, NULL));
    wcscpy(exe, in_dir(L"R\u012Bd\u0101 1.exe"));
    CHECK(CopyFileW(me, exe, FALSE));
    placing();
    DeleteFileW(exe);
    CHECK(RemoveDirectoryW(dir)); /* nothing was left behind */
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
