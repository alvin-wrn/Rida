/*
 * Builds Rīdā. Plain C99 and a C compiler, nothing else:
 *
 *     build.bat [release|debug] [target...] [-j N]
 *
 * Targets: app, plugins, tools, tests, or the id of one plugin ("pdf").
 * Without targets, everything. Sources are found by looking in the folders, so
 * adding a file needs no change here. All paths are relative: the project may
 * live in a folder whose name the compiler cannot spell.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FILES 1024
#define PATH 512

typedef struct List {
    char *v[MAX_FILES];
    int n;
} List;

typedef struct Job {
    HANDLE process, log;
    char label[PATH], logname[PATH];
} Job;

static int debug_build, max_jobs, failed, compiled;
static char out_dir[32] = "build/release";
static Job jobs[64];
static int njobs;

static char *dup(const char *s) {
    char *p = malloc(strlen(s) + 1);
    if (!p) exit(3);
    return strcpy(p, s);
}

static void add(List *l, const char *s) {
    if (l->n == MAX_FILES) {
        puts("too many files");
        exit(3);
    }
    l->v[l->n++] = dup(s);
}

static void make_dirs(const char *file) {
    char p[PATH];
    snprintf(p, sizeof(p), "%s", file);
    for (char *s = p; *s; s++) {
        if (*s != '/') continue;
        *s = 0;
        CreateDirectoryA(p, NULL);
        *s = '/';
    }
}

static void find_sources(List *l, const char *dir, const char *ext) {
    char pat[PATH + 4], full[PATH];
    WIN32_FIND_DATAA d;
    snprintf(pat, sizeof(pat), "%s/*", dir);
    HANDLE h = FindFirstFileA(pat, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.') continue;
        snprintf(full, sizeof(full), "%s/%s", dir, d.cFileName);
        size_t n = strlen(full), e = strlen(ext);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) find_sources(l, full, ext);
        else if (n > e && !strcmp(full + n - e, ext)) add(l, full);
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

static unsigned long long mtime(const char *path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return 0;
    return (unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
}

/* Reads the dependency file gcc writes with -MMD. */
static int up_to_date(const char *obj, const char *dep) {
    unsigned long long t = mtime(obj);
    if (!t) return 0;
    FILE *f = fopen(dep, "rb");
    if (!f) return 0;
    static char buf[1 << 18];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    char *s = strstr(buf, ": ");
    if (!s) return 0;
    for (s = strtok(s + 2, " \r\n"); s; s = strtok(NULL, " \r\n")) {
        if (!strcmp(s, "\\")) continue;
        unsigned long long d = mtime(s);
        if (!d || d > t) return 0;
    }
    return 1;
}

static void reap(int all) {
    while (njobs && (all || njobs >= max_jobs)) {
        HANDLE hs[64];
        for (int i = 0; i < njobs; i++) hs[i] = jobs[i].process;
        DWORD w = WaitForMultipleObjects((DWORD)njobs, hs, FALSE, INFINITE) - WAIT_OBJECT_0;
        if (w >= (DWORD)njobs) exit(3);
        DWORD code = 1;
        GetExitCodeProcess(jobs[w].process, &code);
        CloseHandle(jobs[w].process);
        CloseHandle(jobs[w].log);
        FILE *f = fopen(jobs[w].logname, "rb");
        if (f) {
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0) fwrite(buf, 1, n, stdout);
            fclose(f);
        }
        DeleteFileA(jobs[w].logname);
        if (code) {
            printf("FAILED %s\n", jobs[w].label);
            failed = 1;
        }
        jobs[w] = jobs[--njobs];
    }
}

static void spawn(const char *label, const char *cmd) {
    static int serial;
    reap(0);
    Job *j = &jobs[njobs];
    snprintf(j->label, sizeof(j->label), "%s", label);
    snprintf(j->logname, sizeof(j->logname), "%s/job%lu-%d.log", out_dir, GetCurrentProcessId(), serial++);
    make_dirs(j->logname);
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    j->log = CreateFileA(j->logname, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, 0, NULL);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = j->log;
    char *line = dup(cmd);
    if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        printf("cannot run: %s\n", cmd);
        failed = 1;
        CloseHandle(j->log);
        free(line);
        return;
    }
    free(line);
    CloseHandle(pi.hThread);
    j->process = pi.hProcess;
    njobs++;
}

static void object_name(char *out, size_t n, const char *src) { snprintf(out, n, "%s/obj/%s.o", out_dir, src); }

static void compile(const char *src, const char *flags) {
    char obj[PATH], dep[PATH + 4], cmd[4096];
    object_name(obj, sizeof(obj), src);
    snprintf(dep, sizeof(dep), "%s.d", obj);
    if (up_to_date(obj, dep)) return;
    make_dirs(obj);
    snprintf(cmd, sizeof(cmd),
             "gcc -std=c99 -pedantic -Wall -Wextra -Wno-unused-value -Wno-misleading-indentation %s -DUNICODE -D_UNICODE "
             "-D_WIN32_WINNT=0x0A00 -Ikit/include -Isdk/include %s -MMD -MF %s -c %s -o %s",
             debug_build ? "-O1 -g" : "-O2 -ffunction-sections -fdata-sections", flags, dep, src, obj);
    printf("  %s\n", src);
    fflush(stdout);
    compiled++;
    spawn(src, cmd);
}

/* Links objects through a response file: command lines have a length limit. */
static void link(const char *target, const char *flags, const char *libs, const List *src, unsigned long long newest) {
    char rsp[PATH], cmd[4096];
    snprintf(rsp, sizeof(rsp), "%s.rsp", target);
    make_dirs(rsp);
    FILE *f = fopen(rsp, "wb");
    if (!f) exit(3);
    for (int i = 0; i < src->n; i++) {
        char obj[PATH];
        object_name(obj, sizeof(obj), src->v[i]);
        unsigned long long t = mtime(obj);
        if (t > newest) newest = t;
        fprintf(f, "%s\n", obj);
    }
    fclose(f);
    if (mtime(target) >= newest) return;
    printf("  -> %s\n", target);
    fflush(stdout);
    snprintf(cmd, sizeof(cmd), "gcc -static -Wl,--gc-sections,--no-insert-timestamp %s %s @%s -o %s %s", debug_build ? "" : "-s", flags, rsp, target,
             libs);
    spawn(target, cmd);
}

/* An archive of the kit or of the shared sources: each program takes only what
 * it uses. (--gc-sections alone does not: on Windows the unwind tables keep
 * every function alive.) */
static unsigned long long archive(const char *target, const List *l) {
    char rsp[PATH + 4], cmd[2 * PATH + 64];
    unsigned long long newest = 0;
    snprintf(rsp, sizeof(rsp), "%s.rsp", target);
    make_dirs(rsp);
    FILE *f = fopen(rsp, "wb");
    if (!f) exit(3);
    for (int i = 0; i < l->n; i++) {
        char obj[PATH];
        object_name(obj, sizeof(obj), l->v[i]);
        unsigned long long t = mtime(obj);
        if (t > newest) newest = t;
        fprintf(f, "%s\n", obj);
    }
    fclose(f);
    if (mtime(target) < newest) {
        DeleteFileA(target); /* ar would keep members whose source is gone */
        snprintf(cmd, sizeof(cmd), "gcc-ar rcs %s @%s", target, rsp);
        spawn(target, cmd);
        reap(1);
    }
    return mtime(target);
}

static int wanted(const List *targets, const char *a, const char *b) {
    if (!targets->n) return 1;
    for (int i = 0; i < targets->n; i++)
        if (!strcmp(targets->v[i], a) || (b && !strcmp(targets->v[i], b))) return 1;
    return 0;
}

static void list_dirs(List *l, const char *dir) {
    char pat[PATH + 4];
    WIN32_FIND_DATAA d;
    snprintf(pat, sizeof(pat), "%s/*", dir);
    HANDLE h = FindFirstFileA(pat, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] != '.' && (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) add(l, d.cFileName);
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

typedef struct Unit {
    char name[64], target[PATH], flags[PATH + 64], libs[256], link_flags[128];
    List src;
    int uses_plugin_lib;
} Unit;

static Unit units[64];
static int nunits;

static Unit *unit(const char *name, const char *target) {
    Unit *u = &units[nunits++];
    snprintf(u->name, sizeof(u->name), "%s", name);
    snprintf(u->target, sizeof(u->target), "%s", target);
    return u;
}

#define SYSTEM_LIBS "-ladvapi32 -luser32"

int main(int argc, char **argv) {
    List targets = {{NULL}, 0}, kit = {{NULL}, 0}, shared = {{NULL}, 0};
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    max_jobs = (int)si.dwNumberOfProcessors - 2;
    if (max_jobs < 1) max_jobs = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "debug")) debug_build = 1;
        else if (!strcmp(argv[i], "release")) debug_build = 0;
        else if (!strcmp(argv[i], "-j") && i + 1 < argc) max_jobs = atoi(argv[++i]);
        else add(&targets, argv[i]);
    }
    if (max_jobs < 1) max_jobs = 1;
    if (max_jobs > 60) max_jobs = 60;
    if (debug_build) strcpy(out_dir, "build/debug");

    char path[PATH];
    find_sources(&kit, "kit/src", ".c");
    find_sources(&shared, "plugins/shared", ".c");

    if (wanted(&targets, "app", NULL)) {
        snprintf(path, sizeof(path), "%s/Rida.exe", out_dir);
        Unit *u = unit("app", path);
        find_sources(&u->src, "app/src", ".c");
        strcpy(u->flags, "-Iapp/src");
        strcpy(u->link_flags, "-mwindows -municode");
        strcpy(u->libs, "-lwinhttp -lole32 -loleaut32 -lshell32 -lshlwapi -ldwmapi -lgdi32 -luuid -lws2_32 " SYSTEM_LIBS);
    }
    static const char *const kinds[] = {"formats", "extensions"};
    for (int k = 0; k < 2; k++) {
        List ids = {{NULL}, 0};
        snprintf(path, sizeof(path), "plugins/%s", kinds[k]);
        list_dirs(&ids, path);
        for (int i = 0; i < ids.n; i++) {
            if (!wanted(&targets, "plugins", ids.v[i])) continue;
            snprintf(path, sizeof(path), "%s/plugins/%s/%s.dll", out_dir, ids.v[i], ids.v[i]);
            Unit *u = unit(ids.v[i], path);
            snprintf(path, sizeof(path), "plugins/%s/%s/src", kinds[k], ids.v[i]);
            find_sources(&u->src, path, ".c");
            snprintf(u->flags, sizeof(u->flags), "-DRIDA_PLUGIN_BUILD -Iplugins/shared -I%s", path);
            strcpy(u->link_flags, "-shared");
            strcpy(u->libs, SYSTEM_LIBS);
            u->uses_plugin_lib = k == 0; /* codecs and the HTML engine are for formats */
        }
    }
    static const char *const singles[] = {"tools", "tests"};
    for (int k = 0; k < 2; k++) { /* every file is a program of its own */
        List files = {{NULL}, 0};
        find_sources(&files, singles[k], ".c");
        for (int i = 0; i < files.n; i++) {
            char name[64];
            const char *base = strrchr(files.v[i], '/') + 1;
            snprintf(name, sizeof(name), "%.*s", (int)(strlen(base) - 2), base);
            if (!wanted(&targets, singles[k], name)) continue;
            snprintf(path, sizeof(path), "%s/%s/%s.exe", out_dir, singles[k], name);
            Unit *u = unit(name, path);
            add(&u->src, files.v[i]);
            strcpy(u->libs, "-lgdi32 " SYSTEM_LIBS);
            if (!strcmp(name, "web_test") || !strcmp(name, "markdown_test")) { /* what they check belongs to the plugins */
                strcpy(u->flags, "-I. -Iplugins/shared -Iplugins/formats/markdown/src");
                u->uses_plugin_lib = 1;
            } else if (!strcmp(name, "ai_test")) { /* the servers of AI Mode, without the rest of the app */
                static const char *const parts[] = {"http", "mcp", "mcp_tools", "pipe", "serve", "server", "share_args"};
                for (int p = 0; p < (int)(sizeof(parts) / sizeof(*parts)); p++) {
                    snprintf(path, sizeof(path), "app/src/ai/%s.c", parts[p]);
                    add(&u->src, path);
                }
                strcpy(u->flags, "-Iapp/src");
                strcat(u->libs, " -lws2_32 -lole32");
            } else if (!strcmp(name, "formula_test")) {
                find_sources(&u->src, "app/src/formula", ".c");
                strcpy(u->flags, "-Iapp/src");
            } else if (!strcmp(name, "pagetext_test")) { /* it includes what it checks */
                strcpy(u->flags, "-Iapp/src");
            } else if (!strcmp(name, "beside_test")) {
                add(&u->src, "app/src/views/beside.c");
                strcpy(u->flags, "-Iapp/src");
            } else if (!strcmp(name, "titles_test")) {
                add(&u->src, "app/src/library/titles.c");
                strcpy(u->flags, "-Iapp/src");
            } else if (!strcmp(name, "program_test")) {
                add(&u->src, "app/src/program/release.c");
                strcpy(u->flags, "-Iapp/src");
            }
        }
    }
    if (!nunits) {
        puts("nothing to build");
        return 2;
    }

    int need_shared = 0;
    for (int i = 0; i < nunits; i++) need_shared |= units[i].uses_plugin_lib;
    for (int i = 0; i < kit.n; i++) compile(kit.v[i], "-Ikit/src");
    for (int i = 0; need_shared && i < shared.n; i++) compile(shared.v[i], "-Iplugins/shared");
    for (int i = 0; i < nunits; i++)
        for (int k = 0; k < units[i].src.n; k++) compile(units[i].src.v[k], units[i].flags);
    /* resources: app/res/app.rc */
    char res[PATH] = "";
    if (wanted(&targets, "app", NULL) && mtime("app/res/app.rc")) {
        snprintf(res, sizeof(res), "%s/obj/app.res.o", out_dir);
        unsigned long long t = mtime(res);
        if (t < mtime("app/res/app.rc") || t < mtime("app/src/app_version.h") || t < mtime("app/res/logo.ico") || t < mtime("app/res/app.manifest") || t < mtime("docs/ai-mode-reference.md")) {
            char cmd[1024];
            make_dirs(res);
            snprintf(cmd, sizeof(cmd), "windres -Iapp/res -I. app/res/app.rc -O coff -o %s", res);
            spawn("app.rc", cmd);
        }
    }
    reap(1);
    if (failed) return 1;

    char lib[PATH], kit_lib[PATH];
    snprintf(lib, sizeof(lib), "%s/obj/shared.a", out_dir);
    snprintf(kit_lib, sizeof(kit_lib), "%s/obj/kit.a", out_dir);
    unsigned long long kit_time = archive(kit_lib, &kit), shared_time = need_shared ? archive(lib, &shared) : 0;
    for (int i = 0; i < nunits; i++) {
        Unit *u = &units[i];
        char libs[2 * PATH + 512];
        snprintf(libs, sizeof(libs), "%s %s %s", !strcmp(u->name, "app") ? res : u->uses_plugin_lib ? lib : "", kit_lib, u->libs);
        unsigned long long newest = u->uses_plugin_lib && shared_time > kit_time ? shared_time : kit_time;
        if (!strcmp(u->name, "app") && mtime(res) > newest) newest = mtime(res);
        link(u->target, u->link_flags, libs, &u->src, newest);
    }
    reap(1);
    printf(failed ? "build failed\n" : "ok: %d compiled, %d targets\n", compiled, nunits);
    return failed;
}
