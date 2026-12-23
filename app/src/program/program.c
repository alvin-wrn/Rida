#include "program/program.h"

#include "addons/addons.h"
#include "app_version.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/settings.h"
#include "platform/fetch.h"
#include "platform/shell.h"
#include "platform/window.h"
#include "program/release.h"
#include "ui/ui.h"
#include "views/reader.h"
#include "views/views.h"

#include <stdio.h>

/* Files of the last release, not the API of GitHub: there is no quota. */
#define RELEASES "https://github.com/alvin-wrn/Rida/releases"
#define OFFICIAL RELEASES "/latest/download/app.json"
#define EVERY 86400.0
#define MAX_PROGRAM ((size_t)64 << 20)

static char location[1024] = OFFICIAL;
static ProgramState state;
static Release found;
static char placed[32]; /* the version of the file on the disk, if it is not this one */
static int asked;       /* by the reader: then a failure is told too */
static int tell;        /* a message is waiting for its moment */
static int updated;     /* this is the first time of this version: that is told */
static int restarting;
static wchar_t exe[1024], *reading;

void program_location(const char *l) {
    size_t n = strlen(l);
    snprintf(location, sizeof(location), n && !k_ends_with_i(l, ".json") ? "%s/app.json" : "%s", l);
}

int program_look_on(void) { return setting_num("program.look", 1) != 0; }
void program_look_set(int on) { setting_set_num("program.look", on); }
int program_by_itself(void) { return setting_num("program.auto", 1) != 0; }
void program_by_itself_set(int on) { setting_set_num("program.auto", on); }

ProgramState program_state(void) { return state; }
const char *program_version(void) { return found.version; }
int program_waiting(void) { return state == PROGRAM_FOUND || state == PROGRAM_CLOSED || state == PROGRAM_READY; }

/* ---- is there one? ---- */

typedef struct Look { char from[1024]; Release r; int ok; ProgramState before; } Look;

static void look_work(void *arg) {
    Look *l = arg;
    KBuf b = {0};
    l->ok = fetch(l->from, &b, 65536, NULL) && release_parse(&l->r, (char *)b.data, b.len);
    k_buf_free(&b);
}

static void look_done(void *arg) {
    Look *l = arg;
    if (!l->ok) {
        state = l->before > PROGRAM_LATEST ? l->before : PROGRAM_NO_ANSWER;
    } else if (version_compare(l->r.version, placed[0] ? placed : APP_VERSION) > 0) {
        app_log("program: %s is out", l->r.version);
        found = l->r;
        state = PROGRAM_FOUND;
        if (program_by_itself()) program_get();
        else tell = 1;
    } else {
        state = placed[0] ? PROGRAM_READY : PROGRAM_LATEST;
    }
    k_free(l);
    ui_redraw();
}

void program_look(void) {
    if (state == PROGRAM_LOOKING || state == PROGRAM_GETTING) return;
    Look *l = k_alloc(sizeof(*l));
    k_strlcpy(l->from, location, sizeof(l->from));
    l->before = state;
    state = PROGRAM_LOOKING;
    job_run(JOB_SOON, look_work, look_done, l);
}

/* ---- getting it ---- */

typedef struct Get { Release r; char present[32]; ProgramState result; } Get;

static void get_work(void *arg) {
    Get *g = arg;
    KBuf b = {0};
    g->result = PROGRAM_FAILED;
    if (release_is_file(g->r.sha256, exe)) { /* put by hand, or by another window */
        g->result = PROGRAM_READY;
        return;
    }
    char *url = fetch_resolve(location, g->r.url);
    if (fetch(url, &b, MAX_PROGRAM, NULL)) {
        if (b.len > 2 && b.data[0] == 'M' && b.data[1] == 'Z' && release_is(g->r.sha256, b.data, b.len))
            g->result = release_place(exe, g->present, b.data, b.len) ? PROGRAM_READY : PROGRAM_CLOSED;
        else
            app_log("program: what arrived is not what was published");
    }
    k_free(url);
    k_buf_free(&b);
}

static void get_done(void *arg) {
    Get *g = arg;
    state = g->result;
    if (state == PROGRAM_READY) k_strlcpy(placed, g->r.version, sizeof(placed));
    app_log("program: %s %s", g->r.version, state == PROGRAM_READY ? "is in place" : state == PROGRAM_CLOSED ? "cannot be written" : "did not arrive");
    tell = state != PROGRAM_FAILED || asked;
    asked = 0;
    k_free(g);
    ui_redraw();
}

void program_get(void) {
    if (!found.version[0] || !exe[0] || state == PROGRAM_GETTING || state == PROGRAM_LOOKING || state == PROGRAM_READY) return;
    Get *g = k_alloc(sizeof(*g));
    g->r = found;
    k_strlcpy(g->present, placed[0] ? placed : APP_VERSION, sizeof(g->present));
    state = PROGRAM_GETTING;
    job_run(JOB_SOON, get_work, get_done, g);
}

/* ---- telling ---- */

static void show(const char *version) {
    char url[160];
    snprintf(url, sizeof(url), RELEASES "/tag/v%s", version);
    open_external(url);
}

void program_news(void) { show(found.version[0] ? found.version : APP_VERSION); }

static void on_get(void *user) {
    (void)user;
    asked = 1;
    program_get();
}
static void on_restart(void *user) {
    (void)user;
    program_restart();
}
static void on_page(void *user) {
    (void)user;
    program_news();
}
static void on_present(void *user) {
    (void)user;
    show(APP_VERSION);
}

static void say(void) {
    char s[200];
    const char *v = found.version;
    switch (state) {
    case PROGRAM_FOUND: ui_toast_offer(tr_fill(s, sizeof(s), T(PROGRAM_FOUND_TEXT), v, NULL), T(UPDATE), on_get, NULL); break;
    case PROGRAM_READY: ui_toast_offer(tr_fill(s, sizeof(s), T(PROGRAM_READY_TEXT), v, NULL), T(PROGRAM_RESTART), on_restart, NULL); break;
    case PROGRAM_CLOSED: ui_toast_offer(tr_fill(s, sizeof(s), T(PROGRAM_FOUND_TEXT), v, NULL), T(PROGRAM_BY_HAND), on_page, NULL); break;
    case PROGRAM_FAILED: ui_toast_offer(tr_fill(s, sizeof(s), T(PROGRAM_FAILED_TEXT), v, NULL), T(RETRY), on_get, NULL); break;
    default: break;
    }
}

static void clean_work(void *arg) {
    (void)arg;
    release_clean(exe);
}

static void start(void) {
    const char *last = setting("program.version", "");
    DWORD n = GetModuleFileNameW(NULL, exe, K_COUNT(exe));
    if (!n || n >= K_COUNT(exe)) exe[0] = 0;
    else job_run(JOB_LATER, clean_work, NULL, NULL);
    updated = *last && version_compare(APP_VERSION, last) > 0;
    if (strcmp(last, APP_VERSION)) setting_set("program.version", APP_VERSION);
}

void program_step(void) {
    static double next;
    static int started;
    if (!started) started = 1, start();
    if (ui.time >= next && program_look_on()) {
        next = ui.time + EVERY;
        program_look();
    }
    /* one message at a time: that of the add-ons goes first */
    if ((!tell && !updated) || ui_toast_shown() || catalog_busy() || catalog_state() == CATALOG_LOADING) return;
    if (updated) {
        char s[200];
        ui_toast_offer(tr_fill(s, sizeof(s), T(PROGRAM_UPDATED), APP_VERSION, NULL), T(PROGRAM_NEWS), on_present, NULL);
        updated = 0;
    } else {
        tell = 0;
        say();
    }
}

/* ---- opening it again ---- */

void program_restart(void) {
    k_free(reading);
    reading = NULL;
    if (app_view() == VIEW_READER && reader_active()) {
        const wchar_t *p = reader_path();
        size_t n = p ? (wcslen(p) + 1) * sizeof(wchar_t) : 0;
        if (n) reading = memcpy(k_alloc(n), p, n);
    }
    restarting = 1;
    window_close();
}

/* As CommandLineToArgvW reads it: a path has no quotes, but may end with a bar. */
static void argument(wchar_t *line, size_t size, const wchar_t *a) {
    size_t n = wcslen(line), end = wcslen(a), bars = 0;
    while (bars < end && a[end - 1 - bars] == L'\\') bars++;
    if (n + end + bars + 4 > size) return;
    if (n) line[n++] = L' ';
    line[n++] = L'"';
    memcpy(line + n, a, end * sizeof(wchar_t));
    n += end;
    while (bars--) line[n++] = L'\\';
    line[n++] = L'"';
    line[n] = 0;
}

void program_again(int argc, wchar_t **argv) {
    static wchar_t line[8192];
    wchar_t me[16];
    if (!restarting || !exe[0]) return;
    argument(line, K_COUNT(line), exe);
    for (int i = 1; i + 1 < argc; i++) { /* every option has a value; a document alone is not repeated */
        if (wcsncmp(argv[i], L"--", 2)) continue;
        if (wcscmp(argv[i], L"--after")) argument(line, K_COUNT(line), argv[i]), argument(line, K_COUNT(line), argv[i + 1]);
        i++;
    }
    swprintf(me, K_COUNT(me), L"%lu", GetCurrentProcessId());
    argument(line, K_COUNT(line), L"--after");
    argument(line, K_COUNT(line), me);
    if (reading) argument(line, K_COUNT(line), reading);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

void program_wait(const wchar_t *process) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)wcstoul(process, NULL, 10));
    if (!h) return; /* it has already ended */
    WaitForSingleObject(h, 10000);
    CloseHandle(h);
}
