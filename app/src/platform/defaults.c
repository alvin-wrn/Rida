#include "platform/defaults.h"

#include "addons/addons.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "ui/ui.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>

#define NAME L"R\x012B" L"d\x0101"
#define OURS L"Software\\Rida"
#define CAPABILITIES OURS L"\\Capabilities"
#define CLASSES L"Software\\Classes\\"
#define PAGE L"ms-settings:defaultapps?registeredAppUser=R%C4%ABd%C4%81"
#define ROWS 24
#define EACH 8

typedef enum { LOOK, KEEP, CHOOSE, FORGET } What;
typedef struct Format { DefaultRow row; wchar_t ext[EACH][16]; int n; } Format;
typedef struct Task {
    What what;
    Format v[ROWS];
    int n, registered, failed;
    wchar_t exe[1024];
} Task;

static SRWLOCK lock = SRWLOCK_INIT; /* one at a time in the registry */
static DefaultRow rows[ROWS];
static int nrows, registered, started, looking, busy;
static double looked = -100;

/* ---- the registry, on a worker ---- */

static int get(const wchar_t *key, const wchar_t *name, wchar_t *out, DWORD size) {
    DWORD bytes = size * sizeof(wchar_t);
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, NULL, out, &bytes) == ERROR_SUCCESS;
}

/* 1 if it was something else, 0 if it was already so, -1 if it could not be. */
static int set(const wchar_t *key, const wchar_t *name, const wchar_t *value) {
    wchar_t was[1100];
    if (get(key, name, was, K_COUNT(was)) && !wcscmp(was, value)) return 0;
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value, (DWORD)((wcslen(value) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS ? 1 : -1;
}

static int is_registered(void) {
    wchar_t s[128];
    return get(L"Software\\RegisteredApplications", NAME, s, K_COUNT(s));
}

static void drop_extension(const wchar_t *ext) {
    wchar_t key[128], id[32];
    swprintf(id, K_COUNT(id), L"Rida.%ls", ext);
    swprintf(key, K_COUNT(key), CLASSES L"%ls", id);
    RegDeleteTreeW(HKEY_CURRENT_USER, key);
    swprintf(key, K_COUNT(key), CLASSES L".%ls\\OpenWithProgids", ext);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, key, id);
    /* the key stays, even if empty: it may be of somebody else */
}

static int wanted(const Task *t, const wchar_t *ext) {
    for (int i = 0; i < t->n; i++)
        for (int k = 0; k < t->v[i].n; k++)
            if (!wcscmp(t->v[i].ext[k], ext)) return 1;
    return 0;
}

/* Those registered before that are not in the task; with none in it, all. */
static int drop_others(const Task *t) {
    wchar_t gone[ROWS * EACH][16];
    int n = 0;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, CAPABILITIES L"\\FileAssociations", 0, KEY_READ, &key)) return 0;
    for (DWORD i = 0; n < K_COUNT(gone); i++) {
        wchar_t name[64];
        DWORD len = K_COUNT(name);
        LSTATUS r = RegEnumValueW(key, i, name, &len, NULL, NULL, NULL, NULL);
        if (r == ERROR_MORE_DATA) continue;
        if (r) break;
        if (name[0] == L'.' && len > 1 && len <= 16 && !wanted(t, name + 1)) wcscpy(gone[n++], name + 1);
    }
    RegCloseKey(key);
    for (int i = 0; i < n; i++) {
        wchar_t value[20];
        swprintf(value, K_COUNT(value), L".%ls", gone[i]);
        drop_extension(gone[i]);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, CAPABILITIES L"\\FileAssociations", value);
    }
    return n;
}

static int write_all(Task *t) {
    wchar_t command[1100], icon[1100], key[128], id[32], dot[20], name[80];
    int changed = drop_others(t);
#define PUT(k, n, v)                       \
    do {                                   \
        int r_ = set(k, n, v);             \
        if (r_ < 0) t->failed = 1;         \
        else changed += r_;                \
    } while (0)
    swprintf(command, K_COUNT(command), L"\"%ls\" \"%%1\"", t->exe);
    swprintf(icon, K_COUNT(icon), L"\"%ls\",0", t->exe);
    for (int i = 0; i < t->n; i++)
        for (int k = 0; k < t->v[i].n; k++) {
            const wchar_t *ext = t->v[i].ext[k];
            MultiByteToWideChar(CP_UTF8, 0, t->v[i].row.name, -1, name, K_COUNT(name));
            name[K_COUNT(name) - 1] = 0;
            swprintf(id, K_COUNT(id), L"Rida.%ls", ext);
            swprintf(dot, K_COUNT(dot), L".%ls", ext);
            swprintf(key, K_COUNT(key), CLASSES L"%ls", id);
            PUT(key, NULL, name);
            swprintf(key, K_COUNT(key), CLASSES L"%ls\\DefaultIcon", id);
            PUT(key, NULL, icon);
            swprintf(key, K_COUNT(key), CLASSES L"%ls\\shell\\open\\command", id);
            PUT(key, NULL, command);
            swprintf(key, K_COUNT(key), CLASSES L".%ls\\OpenWithProgids", ext);
            PUT(key, id, L"");
            PUT(CAPABILITIES L"\\FileAssociations", dot, id);
        }
    PUT(CAPABILITIES, L"ApplicationName", NAME);
    PUT(CAPABILITIES, L"ApplicationDescription", L"A light document reader");
    PUT(CAPABILITIES, L"ApplicationIcon", icon);
    PUT(OURS, L"Program", t->exe);
    PUT(L"Software\\RegisteredApplications", NAME, CAPABILITIES); /* last: now it counts */
#undef PUT
    return changed;
}

static void forget_all(void) {
    Task none;
    memset(&none, 0, sizeof(none));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", NAME);
    drop_others(&none);
    RegDeleteTreeW(HKEY_CURRENT_USER, CAPABILITIES);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, OURS, L"Program");
    SHDeleteEmptyKeyW(HKEY_CURRENT_USER, OURS);
}

/* Another copy that still exists is not pushed aside: it has to be asked for. */
static int belongs_here(const Task *t) {
    wchar_t program[1024];
    if (!is_registered()) return 0;
    return !get(OURS, L"Program", program, K_COUNT(program)) || !_wcsicmp(program, t->exe) || GetFileAttributesW(program) == INVALID_FILE_ATTRIBUTES;
}

static void look(Task *t) {
    for (int i = 0; i < t->n; i++) {
        Format *f = &t->v[i];
        f->row.ours = f->n > 0;
        for (int k = 0; k < f->n && f->row.ours; k++) {
            wchar_t dot[20], s[1024];
            DWORD n = K_COUNT(s);
            swprintf(dot, K_COUNT(dot), L".%ls", f->ext[k]);
            if (SUCCEEDED(AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_EXECUTABLE, dot, NULL, s, &n)) && !_wcsicmp(s, t->exe)) continue;
            f->row.ours = 0;
            n = K_COUNT(s);
            if (FAILED(AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_FRIENDLYAPPNAME, dot, NULL, s, &n))) continue;
            char *u = k_wide_to_utf8(s);
            k_strlcpy(f->row.program, u, sizeof(f->row.program));
            k_free(u);
        }
    }
    t->registered = is_registered();
}

static void work(void *arg) {
    Task *t = arg;
    int changed = 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    AcquireSRWLockExclusive(&lock);
    if (t->what == CHOOSE || (t->what == KEEP && belongs_here(t))) changed = write_all(t);
    if (t->what == FORGET) forget_all(), changed = 1;
    if (changed) {
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_DWORD | SHCNF_FLUSH, NULL, NULL);
        app_log("defaults: %s%s", t->what == FORGET ? "taken back" : "registered", t->failed ? ", not all of it" : "");
        if (t->what == CHOOSE) Sleep(1000); /* what Windows asks for before its page is right */
    }
    if (t->what == CHOOSE && !t->failed) {
        INT_PTR r = (INT_PTR)ShellExecuteW(NULL, L"open", PAGE, NULL, NULL, SW_SHOWNORMAL);
        if (r <= 32) t->failed = 1;
    }
    look(t);
    ReleaseSRWLockExclusive(&lock);
    CoUninitialize();
}

/* ---- the rest ---- */

static void done(void *arg) {
    Task *t = arg;
    if (t->what == LOOK) looking = 0;
    if (t->what == CHOOSE || t->what == FORGET) busy = 0;
    for (int i = 0; i < t->n; i++) rows[i] = t->v[i].row;
    nrows = t->n;
    registered = t->registered;
    looked = ui.time;
    if (t->failed && t->what == CHOOSE) ui_toast(T(DEFAULTS_FAILED));
    k_free(t);
    ui_redraw();
}

/* Letters and figures only: they become names of keys. */
static int plain(const char *s, wchar_t *out) {
    int n = 0;
    for (; s[n] && n < 15; n++) {
        int c = s[n] >= 'A' && s[n] <= 'Z' ? s[n] | 32 : s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return 0;
        out[n] = (wchar_t)c;
    }
    out[n] = 0;
    return n && !s[n];
}

static void run(What what) {
    Task *t = k_alloc(sizeof(*t));
    t->what = what;
    for (int i = 0; i < addons_count() && t->n < ROWS; i++) {
        const Addon *a = addons_at(i);
        Format *f = &t->v[t->n];
        if (a->kind != ADDON_FORMAT || !addon_enabled(a)) continue;
        for (int k = 0; k < a->nextensions && f->n < EACH; k++) {
            if (!plain(a->extensions[k], f->ext[f->n]) || wanted(t, f->ext[f->n])) continue;
            f->n++;
            size_t at = strlen(f->row.extensions);
            snprintf(f->row.extensions + at, sizeof(f->row.extensions) - at, "%s.%s", at ? "  " : "", a->extensions[k]);
        }
        k_strlcpy(f->row.name, a->name, sizeof(f->row.name));
        if (f->n) t->n++;
        else memset(f, 0, sizeof(*f));
    }
    DWORD n = GetModuleFileNameW(NULL, t->exe, K_COUNT(t->exe));
    if (!n || n >= K_COUNT(t->exe)) {
        k_free(t);
        return;
    }
    if (what == LOOK) looking = 1;
    if (what == CHOOSE || what == FORGET) busy = 1;
    job_run(JOB_SOON, work, done, t);
}

void defaults_start(void) { started = 1; }

void defaults_formats_changed(void) {
    looked = -100;
    if (started) run(KEEP);
}

int defaults_rows(const DefaultRow **v) {
    /* the reader may be coming back from the page of Windows */
    if (!looking && !busy && ui.time - looked > 1.5) run(LOOK);
    *v = rows;
    return nrows;
}

int defaults_registered(void) { return registered; }
int defaults_busy(void) { return busy; }
void defaults_choose(void) { if (!busy) run(CHOOSE); }
void defaults_forget(void) { if (!busy) run(FORGET); }
