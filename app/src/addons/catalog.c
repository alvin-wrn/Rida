/*
 * The catalog is one file, plugins/index.json in the repository, downloaded as
 * any other file. No API is involved, so there is no quota to run out of, and
 * searching is done here.
 */
#include "addons/addons.h"
#include "addons/extensions.h"
#include "addons/updates.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "platform/fetch.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define OFFICIAL "https://raw.githubusercontent.com/alvin-wrn/Rida/main/plugins/index.json"
#define MAX_FILE ((size_t)64 << 20)

static char location[1024] = OFFICIAL; /* where the present one came from */
static int official = 1;
static CatalogState state;
static KArena arena;
static Addon *items;
static int count, installing;

void catalog_location(const char *l) {
    if (!l) return;
    size_t n = strlen(l);
    official = 0;
    int folder = n && !k_ends_with_i(l, ".json");
    snprintf(location, sizeof(location), folder ? "%s/index.json" : "%s", l);
}

CatalogState catalog_state(void) { return state; }
int catalog_count(void) { return count; }
Addon *catalog_at(int i) { return &items[i]; }
int catalog_busy(void) { return installing; }

Addon *catalog_find(const char *id) {
    for (int i = 0; i < count; i++)
        if (!strcmp(items[i].id, id)) return &items[i];
    return NULL;
}

int version_compare(const char *a, const char *b) {
    for (;;) {
        char *ea, *eb;
        long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);
        if (x != y) return x > y ? 1 : -1;
        if (*ea != '.' && *eb != '.') return 0;
        a = *ea == '.' ? ea + 1 : "0";
        b = *eb == '.' ? eb + 1 : "0";
    }
}

/* ---- refresh ---- */

typedef struct Refresh { KBuf data; int ok; char from[1024]; } Refresh;

static void refresh_work(void *arg) {
    Refresh *r = arg;
    r->ok = fetch(r->from, &r->data, (size_t)8 << 20, NULL);
    if (r->ok || !official) return;
    /* without connection: a folder that came with the program, if there is one */
    wchar_t exe[1024];
    DWORD n = GetModuleFileNameW(NULL, exe, 1024);
    if (!n || n >= 1024) return;
    wchar_t *dir = path_parent(exe), *file = path_join(dir, L"catalog\\index.json");
    char *u = k_wide_to_utf8(file);
    k_buf_free(&r->data);
    if (GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES) {
        k_strlcpy(r->from, u, sizeof(r->from));
        r->ok = fetch(r->from, &r->data, (size_t)8 << 20, NULL);
        app_log("catalog: not reachable, using the one beside the program");
    }
    k_free(u);
    k_free(file);
    k_free(dir);
}

static int by_name(const void *a, const void *b) { return k_stricmp(((const Addon *)a)->name, ((const Addon *)b)->name); }

static void refresh_done(void *arg) {
    Refresh *r = arg;
    KArena fresh = {0};
    const KJson *j = r->ok ? k_json_parse(&fresh, (char *)r->data.data, r->data.len) : NULL, *l = k_json_get(j, "plugins");
    if (l && l->type == K_JSON_ARRAY) {
        k_strlcpy(location, r->from, sizeof(location));
        k_arena_free(&arena);
        arena = fresh;
        k_free(items);
        items = k_alloc((size_t)(l->count + 1) * sizeof(*items));
        count = 0;
        for (const KJson *c = l->child; c; c = c->next) {
            if (addon_parse(&items[count], &arena, c)) count++;
            else app_log("catalog: skipped %s", k_json_str(c, "id", "?"));
        }
        qsort(items, (size_t)count, sizeof(*items), by_name);
        state = CATALOG_READY;
        app_log("catalog: %d add-ons", count);
    } else {
        k_arena_free(&fresh);
        state = count ? CATALOG_READY : CATALOG_ERROR;
    }
    k_buf_free(&r->data);
    k_free(r);
}

void catalog_refresh(void) {
    /* entries being installed point into the current catalog */
    if (state == CATALOG_LOADING || installing) return;
    state = CATALOG_LOADING;
    Refresh *r = k_alloc(sizeof(*r));
    k_strlcpy(r->from, official ? OFFICIAL : location, sizeof(r->from));
    job_run(JOB_NOW, refresh_work, refresh_done, r);
}

/* ---- install ---- */

typedef struct Install {
    Addon *a;
    wchar_t *dir;
    int use;
    enum { FAILED, DAMAGED, DONE } result;
} Install;

/* Removed and installed again, the files are still there until the next start,
 * and a DLL that was used cannot be written over: what is right is left alone. */
static int already(const wchar_t *path, const char *sha256) {
    size_t n;
    char hex[65] = "";
    u8 *d = k_file_load(path, &n);
    if (d) k_sha256_hex(d, n, hex);
    k_free(d);
    return !k_stricmp(hex, sha256);
}

static void install_work(void *arg) {
    Install *in = arg;
    Addon *a = in->a;
    KBuf files[K_COUNT(a->files)];
    memset(files, 0, sizeof(files));
    int ok = a->nfiles > 0, have[K_COUNT(a->files)] = {0};
    const wchar_t *dir = in->dir;
    in->result = FAILED;
    /* everything is downloaded and checked before anything is written */
    for (int i = 0; ok && i < a->nfiles; i++) {
        wchar_t *p = path_join_utf8(dir, a->files[i].path);
        have[i] = already(p, a->files[i].sha256);
        k_free(p);
        if (have[i]) continue;
        char *url = fetch_resolve(location, a->files[i].url), hex[65];
        ok = fetch(url, &files[i], MAX_FILE, &a->received);
        k_free(url);
        if (!ok) break;
        k_sha256_hex(files[i].data, files[i].len, hex);
        if (k_stricmp(hex, a->files[i].sha256)) {
            in->result = DAMAGED;
            ok = 0;
        }
    }
    for (int i = 0; ok && i < a->nfiles; i++) {
        if (have[i]) continue;
        wchar_t *p = path_join_utf8(dir, a->files[i].path), *parent = path_parent(p);
        ok = path_make_dirs(parent) && k_file_save(p, files[i].data, files[i].len);
        k_free(parent);
        k_free(p);
    }
    if (ok) in->result = DONE;
    for (int i = 0; i < a->nfiles; i++) k_buf_free(&files[i]);
}

static void install_done(void *arg) {
    Install *in = arg;
    Addon *a = in->a;
    char text[256];
    installing--;
    a->busy = 0;
    if (in->result == DONE && !addon_register(a, in->dir)) in->result = FAILED;
    if (in->result == DONE) {
        if (in->use) addon_use(a->id);
        if (a->kind == ADDON_EXTENSION) extension_start(a->id);
        app_log("installed %s %s", a->id, a->version);
        if (!in->use && !updates_running()) ui_toast(tr_fill(text, sizeof(text), T(INSTALL_DONE), a->name, NULL));
    } else {
        app_log("install of %s failed (%d)", a->id, in->result);
        if (i18n_language()[0] && !updates_running()) ui_toast(tr_fill(text, sizeof(text), in->result == DAMAGED ? T(INSTALL_DAMAGED) : T(INSTALL_FAILED), a->name, NULL));
    }
    k_free(in->dir);
    k_free(in);
}

void catalog_follow_language(void) {
    static int asked, done;
    if (done || !i18n_missing()) return;
    if (!asked && state == CATALOG_IDLE) catalog_refresh();
    asked = 1;
    if (state != CATALOG_READY) return;
    done = 1;
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        Addon *c = a->kind == ADDON_LANGUAGE && addon_in_use(a) ? catalog_find(a->id) : NULL;
        if (c && version_compare(c->version, a->version) > 0) catalog_install(c, 1);
    }
}

void catalog_install(Addon *a, int use) {
    if (a->busy) return;
    a->busy = 1;
    a->received = 0;
    installing++;
    Install *in = k_alloc(sizeof(*in));
    in->a = a;
    in->dir = addon_dir(a);
    in->use = use;
    job_run(JOB_NOW, install_work, install_done, in);
}

/* ---- words for the first run ---- */

Addon *catalog_own_language(void) {
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = L"";
    GetUserDefaultLocaleName(locale, K_COUNT(locale));
    char *mine = k_wide_to_utf8(locale);
    Addon *best = NULL;
    for (int i = 0; i < count; i++) {
        Addon *a = &items[i];
        if (a->kind != ADDON_LANGUAGE) continue;
        const char *l = k_json_str(a->json, "locale", a->id);
        size_t n = strlen(l);
        int same = !k_strnicmp(l, mine, n) && (!mine[n] || mine[n] == '-');
        if (!best || same || !strcmp(a->id, "en")) best = a; /* English for the rest */
        if (same) break;
    }
    k_free(mine);
    return best;
}

typedef struct Borrow { char *url, locale[32], sha256[65]; KBuf data; int ok; } Borrow;

static void borrow_work(void *arg) {
    Borrow *b = arg;
    char hex[65];
    b->ok = fetch(b->url, &b->data, 4 << 20, NULL);
    if (!b->ok) return;
    k_sha256_hex(b->data.data, b->data.len, hex);
    b->ok = !k_stricmp(hex, b->sha256);
}

static void borrow_done(void *arg) {
    Borrow *b = arg;
    if (b->ok && !i18n_language()[0]) i18n_load_text(b->locale, (char *)b->data.data, b->data.len);
    k_buf_free(&b->data);
    k_free(b->url);
    k_free(b);
    ui_redraw();
}

void catalog_borrow_language(void) {
    static int asked;
    const Addon *a = asked || i18n_language()[0] || state != CATALOG_READY ? NULL : catalog_own_language();
    for (int i = 0; a && i < a->nfiles; i++) {
        if (strcmp(a->files[i].path, a->entry)) continue;
        Borrow *b = k_alloc(sizeof(*b));
        asked = 1;
        b->url = fetch_resolve(location, a->files[i].url);
        k_strlcpy(b->locale, k_json_str(a->json, "locale", a->id), sizeof(b->locale));
        k_strlcpy(b->sha256, a->files[i].sha256, sizeof(b->sha256));
        job_run(JOB_NOW, borrow_work, borrow_done, b);
        return;
    }
}

/* ---- presentation pages ---- */

static struct { char id[64]; char *text; int loading; } readme;

typedef struct Readme { char id[64]; char *url; KBuf data; int ok; } Readme;

static void readme_work(void *arg) {
    Readme *r = arg;
    r->ok = fetch(r->url, &r->data, 1 << 20, NULL);
}

static void readme_done(void *arg) {
    Readme *r = arg;
    if (!strcmp(r->id, readme.id)) {
        k_free(readme.text);
        readme.text = k_strndup(r->ok ? (char *)r->data.data : "", r->ok ? r->data.len : 0);
        readme.loading = 0;
    }
    k_buf_free(&r->data);
    k_free(r->url);
    k_free(r);
}

const char *catalog_readme(Addon *a) {
    if (!a->readme) return "";
    if (strcmp(readme.id, a->id)) {
        k_strlcpy(readme.id, a->id, sizeof(readme.id));
        k_free(readme.text);
        readme.text = NULL;
        readme.loading = 1;
        Readme *r = k_alloc(sizeof(*r));
        k_strlcpy(r->id, a->id, sizeof(r->id));
        r->url = fetch_resolve(location, a->readme);
        job_run(JOB_NOW, readme_work, readme_done, r);
    }
    return readme.text;
}

const char *catalog_readme_base(const Addon *a) {
    static char base[1200];
    char *u = fetch_resolve(location, a->readme ? a->readme : "");
    k_strlcpy(base, u, sizeof(base));
    k_free(u);
    return base;
}
