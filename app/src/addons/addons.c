#include "addons/addons.h"

#include "addons/extensions.h"
#include "addons/place.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "core/theme.h"
#include "ui/icons.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define ADDON_API 1

typedef struct Installed {
    Addon a;
    KArena arena;
    wchar_t *dir;
} Installed;

static Installed *list[256];
static int count;
static u32 generation = 1;

static const char *const kinds[ADDON_KINDS] = {"format", "theme", "language", "extension"};

const char *addon_kind_id(AddonKind k) { return kinds[k]; }

const char *addon_kind_icon(AddonKind k) {
    static const char *const icons[ADDON_KINDS] = {ICON_FORMAT, ICON_THEME, ICON_LANGUAGE, ICON_EXTENSION};
    return icons[k];
}

/* Ids, versions and file names become paths: only harmless characters pass. */
static int safe_name(const char *s, int slashes) {
    if (!s || !*s || *s == '.' || strlen(s) > 100 || strstr(s, "..")) return 0;
    for (; *s; s++) {
        int ok = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_' ||
                 *s == '.' || (slashes && *s == '/' && s[1] && s[1] != '.');
        if (!ok) return 0;
    }
    return 1;
}

int addon_parse(Addon *a, KArena *arena, const KJson *j) {
    memset(a, 0, sizeof(*a));
    const char *type = k_json_str(j, "type", "");
    int kind = 0;
    while (kind < ADDON_KINDS && strcmp(kinds[kind], type)) kind++;
    a->kind = (AddonKind)kind;
    a->json = j;
    a->id = k_json_str(j, "id", NULL);
    a->version = k_json_str(j, "version", NULL);
    a->name = k_json_str(j, "name", a->id);
    a->author = k_json_str(j, "author", "");
    a->icon = k_json_str(j, "icon", NULL);
    a->entry = k_json_str(j, "entry", NULL);
    a->readme = k_json_str(j, "readme", NULL);
    if (kind == ADDON_KINDS || !safe_name(a->id, 0) || !safe_name(a->version, 0) || !safe_name(a->entry, 0)) return 0;
    if (k_json_num(j, "api", 0) != ADDON_API) return 0; /* made for another Rīdā */
    const KJson *v = k_json_get(j, "extensions");
    for (const KJson *c = v ? v->child : NULL; c && a->nextensions < K_COUNT(a->extensions); c = c->next)
        if (c->type == K_JSON_STRING) a->extensions[a->nextensions++] = c->str;
    v = k_json_get(j, "preview");
    int i = 0;
    for (const KJson *c = v ? v->child : NULL; c && i < K_COUNT(a->preview); c = c->next, i++) {
        const char *s = c->type == K_JSON_STRING && c->str[0] == '#' ? c->str + 1 : "";
        u32 rgb = 0;
        for (; *s; s++) rgb = rgb << 4 | (u32)(*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
        a->preview[i] = 0xFF000000u | rgb;
    }
    v = k_json_get(j, "files");
    for (const KJson *c = v ? v->child : NULL; c && a->nfiles < K_COUNT(a->files); c = c->next) {
        AddonFile *f = &a->files[a->nfiles];
        f->path = k_json_str(c, "path", NULL);
        f->url = k_json_str(c, "url", f->path);
        f->sha256 = k_json_str(c, "sha256", "");
        f->size = k_json_num(c, "size", 0);
        if (!safe_name(f->path, 1) || strlen(f->sha256) != 64) return 0;
        a->size += f->size;
        a->nfiles++;
    }
    (void)arena;
    return 1;
}

const char *addon_description(const Addon *a) {
    const KJson *d = k_json_get(a->json, "description");
    if (!d) return "";
    if (d->type == K_JSON_STRING) return d->str;
    return k_json_str(d, i18n_language(), k_json_str(d, "en", d->child && d->child->str ? d->child->str : ""));
}

int addons_count(void) { return count; }
const Addon *addons_at(int i) { return &list[i]->a; }
u32 addons_generation(void) { return generation; }

static int index_of(const char *id) {
    for (int i = 0; i < count; i++)
        if (!strcmp(list[i]->a.id, id)) return i;
    return -1;
}

/* An update goes beside the version it replaces, wherever the reader has put it. */
wchar_t *addon_dir(const Addon *a) {
    int i = index_of(a->id);
    if (i >= 0 && a == &list[i]->a) return path_dup(list[i]->dir);
    wchar_t *up = i < 0 ? NULL : path_parent(list[i]->dir), *own = k_utf8_to_wide(a->id), *dir;
    if (up && !_wcsicmp(path_file_name(up), own)) {
        dir = path_join_utf8(up, a->version);
    } else {
        char rel[256];
        wchar_t *root = place_root();
        snprintf(rel, sizeof(rel), "%ss/%s/%s", kinds[a->kind], a->id, a->version);
        dir = path_join_utf8(root, rel);
        k_free(root);
    }
    k_free(own);
    k_free(up);
    return dir;
}

const Addon *addons_find(const char *id) {
    int i = index_of(id);
    return i < 0 ? NULL : &list[i]->a;
}

int addons_count_kind(AddonKind kind) {
    int n = 0;
    for (int i = 0; i < count; i++) n += list[i]->a.kind == kind && addon_enabled(&list[i]->a);
    return n;
}

int addon_enabled(const Addon *a) {
    char key[128];
    snprintf(key, sizeof(key), "off.%s", a->id);
    return !setting(key, NULL);
}

int addon_enable(const char *id, int on) {
    char key[128];
    int i = index_of(id);
    if (i < 0) return 0;
    const Addon *a = &list[i]->a;
    if (addon_enabled(a) == !!on) return 1;
    if (!on && a->kind == ADDON_FORMAT && addons_count_kind(ADDON_FORMAT) < 2) return 0;
    snprintf(key, sizeof(key), "off.%s", id);
    setting_set(key, on ? NULL : "1");
    settings_save();
    if (a->kind == ADDON_EXTENSION && on) extension_start(id);
    else if (a->kind == ADDON_EXTENSION) extension_stop(id);
    generation++;
    return 1;
}

/* The arena of a replaced entry is not freed: a job may still be reading it.
 * It is a few hundred bytes per installation. */
static Installed *read_dir(const wchar_t *dir) {
    wchar_t *p = path_join(dir, L"plugin.json");
    size_t n;
    u8 *d = k_file_load(p, &n);
    k_free(p);
    Installed *e = k_alloc(sizeof(*e));
    const KJson *j = d ? k_json_parse(&e->arena, (char *)d, n) : NULL;
    k_free(d);
    if (j && addon_parse(&e->a, &e->arena, j)) {
        e->dir = path_dup(dir);
        return e;
    }
    char *u = k_wide_to_utf8(path_file_name(dir));
    app_log("add-on in %s is not usable", u);
    k_free(u);
    k_arena_free(&e->arena);
    k_free(e);
    return NULL;
}

/* Of the same add-on twice, the newest counts. */
static void add_found(const wchar_t *dir, void *user) {
    (void)user;
    Installed *e = read_dir(dir);
    int i = e ? index_of(e->a.id) : -1;
    if (!e || (i < 0 && count == K_COUNT(list)) || (i >= 0 && version_compare(list[i]->a.version, e->a.version) >= 0)) return;
    if (i < 0) i = count++;
    list[i] = e;
}

int addon_register(const Addon *a, const wchar_t *dir) {
    Installed *e = read_dir(dir);
    if (!e || strcmp(e->a.id, a->id)) return 0;
    int i = index_of(a->id);
    if (i < 0 && count == K_COUNT(list)) return 0;
    place_sign(dir, a);
    if (i < 0) i = count++;
    else if (_wcsicmp(list[i]->dir, dir)) place_discard(list[i]->dir);
    list[i] = e;
    generation++;
    return 1;
}

/* Until 0.1 the settings said which version was in use, and the others in the
 * folder were waiting to be deleted. */
static void retire(const wchar_t *dir, void *user) {
    (void)user;
    char key[128];
    wchar_t *up = path_parent(dir);
    char *id = up ? k_wide_to_utf8(path_file_name(up)) : NULL, *version = k_wide_to_utf8(path_file_name(dir));
    snprintf(key, sizeof(key), "addon.%s", id ? id : "");
    if (strcmp(setting(key, ""), version)) place_discard(dir);
    k_free(version);
    k_free(id);
    k_free(up);
}

static void read_all(void) {
    wchar_t *root = place_root();
    place_scan(root, add_found, NULL);
    k_free(root);
    generation++;
}

int addon_in_use(const Addon *a) {
    if (a->kind == ADDON_LANGUAGE) return !strcmp(setting("language", ""), a->id);
    if (a->kind == ADDON_THEME) return !strcmp(setting("theme", ""), a->id);
    return 0;
}

int addon_use(const char *id) {
    const Addon *a = addons_find(id);
    if (!a || (a->kind != ADDON_LANGUAGE && a->kind != ADDON_THEME)) return 0;
    wchar_t *dir = addon_dir(a), *file = path_join_utf8(dir, a->entry);
    int ok;
    if (a->kind == ADDON_LANGUAGE) {
        ok = i18n_load(k_json_str(a->json, "locale", a->id), file);
        if (ok) {
            setting_set("language", id);
            extensions_emit_text(RIDA_EVENT_LANGUAGE_CHANGED, i18n_language());
        }
    } else {
        ok = theme_load(id, file);
        if (ok) {
            setting_set("theme", id);
            extensions_emit_text(RIDA_EVENT_THEME_CHANGED, id);
        }
    }
    k_free(file);
    k_free(dir);
    return ok;
}

int addon_chosen(AddonKind kind) {
    for (int i = 0; i < count; i++)
        if (list[i]->a.kind == kind && addon_in_use(&list[i]->a)) return 1;
    return 0;
}

/* Applies any installed one that can be read, other than `except`. */
static int use_another(AddonKind kind, const char *except) {
    for (int i = 0; i < count; i++)
        if (list[i]->a.kind == kind && (!except || strcmp(list[i]->a.id, except)) && addon_use(list[i]->a.id)) return 1;
    return 0;
}

int addon_remove(const char *id) {
    char key[128];
    int i = index_of(id);
    if (i < 0) return 0;
    Addon *a = &list[i]->a;
    if (a->kind != ADDON_EXTENSION && addons_count_kind(a->kind) - addon_enabled(a) < 1) return 0;
    if (addon_in_use(a) && !use_another(a->kind, id)) return 0;
    if (a->kind == ADDON_EXTENSION) extension_stop(id);
    place_discard(list[i]->dir);
    snprintf(key, sizeof(key), "off.%s", id); /* installed again, it starts on */
    setting_set(key, NULL);
    settings_save();
    list[i] = list[--count];
    generation++;
    return 1;
}

static void use_chosen(void);

void addons_load(void) {
    if (!setting("addons.read", NULL)) {
        wchar_t *root = place_root();
        if (setting("setup", NULL)) place_scan(root, retire, NULL);
        k_free(root);
        setting_set("addons.read", "1");
    }
    place_clean();
    read_all();
    theme_builtin(1); /* colours for the window that asks for a theme */
    use_chosen();
}

/* What is in the folder now, which may have been arranged by hand. */
void addons_reload(void) {
    char was[K_COUNT(list)][64];
    int n = 0;
    for (int i = 0; i < count; i++)
        if (list[i]->a.kind == ADDON_EXTENSION) k_strlcpy(was[n++], list[i]->a.id, sizeof(was[0]));
    count = 0;
    read_all();
    for (int i = 0; i < n; i++)
        if (!addons_find(was[i])) extension_stop(was[i]);
    for (int i = 0; setting("setup", NULL) && i < count; i++)
        if (list[i]->a.kind == ADDON_EXTENSION && !extension_running(list[i]->a.id)) extension_start(list[i]->a.id);
    use_chosen();
}

/* The language and the theme of the settings, or any other if they are gone. */
static void use_chosen(void) {
    const char *lang = setting("language", NULL), *th = setting("theme", NULL);
    if (!lang || !addon_use(lang)) {
        setting_set("language", NULL);
        use_another(ADDON_LANGUAGE, NULL);
    }
    if (!th || !addon_use(th)) {
        setting_set("theme", NULL);
        use_another(ADDON_THEME, NULL);
    }
}
