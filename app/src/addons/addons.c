#include "addons/addons.h"

#include "addons/extensions.h"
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
} Installed;

static Installed *list[256];
static int count;
static u32 generation = 1;

static const char *const kinds[ADDON_KINDS] = {"format", "theme", "language", "extension"};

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

wchar_t *addon_dir(const Addon *a) {
    char rel[256];
    snprintf(rel, sizeof(rel), "addons/%s/%s", a->id, a->version);
    return path_join_utf8(path_data_dir(), rel);
}

int addons_count(void) { return count; }
const Addon *addons_at(int i) { return &list[i]->a; }
u32 addons_generation(void) { return generation; }

static int index_of(const char *id) {
    for (int i = 0; i < count; i++)
        if (!strcmp(list[i]->a.id, id)) return i;
    return -1;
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
static int add(const char *id, const char *version) {
    char rel[256];
    if (!safe_name(id, 0) || !safe_name(version, 0) || count == K_COUNT(list)) return 0;
    snprintf(rel, sizeof(rel), "addons/%s/%s/plugin.json", id, version);
    wchar_t *p = path_join_utf8(path_data_dir(), rel);
    size_t n;
    u8 *d = k_file_load(p, &n);
    k_free(p);
    Installed *e = k_alloc(sizeof(*e));
    const KJson *j = d ? k_json_parse(&e->arena, (char *)d, n) : NULL;
    k_free(d);
    if (!j || !addon_parse(&e->a, &e->arena, j) || strcmp(e->a.id, id) || strcmp(e->a.version, version)) {
        app_log("add-on %s %s is not usable", id, version);
        k_arena_free(&e->arena);
        k_free(e);
        return 0;
    }
    int i = index_of(id);
    if (i < 0) i = count++;
    list[i] = e;
    generation++;
    return 1;
}

int addon_register(const char *id, const char *version) {
    char key[128];
    if (!add(id, version)) return 0;
    snprintf(key, sizeof(key), "addon.%s", id);
    setting_set(key, version);
    settings_save();
    return 1;
}

static void add_setting(const char *key, const char *value, void *user) {
    (void)user;
    add(key + strlen("addon."), value);
}

/* Removes versions that are no longer registered. */
static void clean(void) {
    wchar_t *root = path_join(path_data_dir(), L"addons"), *pat = path_join(root, L"*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (d.cFileName[0] == L'.' || !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            char *id = k_wide_to_utf8(d.cFileName), key[128];
            snprintf(key, sizeof(key), "addon.%s", id);
            const char *keep = setting(key, NULL);
            wchar_t *dir = path_join(root, d.cFileName);
            if (!keep) {
                path_remove_tree(dir);
            } else {
                wchar_t *vp = path_join(dir, L"*"), *wk = k_utf8_to_wide(keep);
                WIN32_FIND_DATAW v;
                HANDLE hv = FindFirstFileW(vp, &v);
                if (hv != INVALID_HANDLE_VALUE) {
                    do {
                        if (v.cFileName[0] == L'.' || !wcscmp(v.cFileName, wk)) continue;
                        wchar_t *old = path_join(dir, v.cFileName);
                        path_remove_tree(old);
                        k_free(old);
                    } while (FindNextFileW(hv, &v));
                    FindClose(hv);
                }
                k_free(wk);
                k_free(vp);
            }
            k_free(dir);
            k_free(id);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    k_free(pat);
    k_free(root);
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
    snprintf(key, sizeof(key), "addon.%s", id);
    setting_set(key, NULL);
    snprintf(key, sizeof(key), "off.%s", id); /* installed again, it starts on */
    setting_set(key, NULL);
    settings_save();
    list[i] = list[--count];
    generation++;
    return 1;
}

void addons_load(void) {
    clean();
    setting_each("addon.", add_setting, NULL);
    const char *lang = setting("language", NULL), *th = setting("theme", NULL);
    theme_builtin(1); /* colours for the window that asks for a theme */
    if (!lang || !addon_use(lang)) {
        setting_set("language", NULL);
        use_another(ADDON_LANGUAGE, NULL);
    }
    if (!th || !addon_use(th)) {
        setting_set("theme", NULL);
        use_another(ADDON_THEME, NULL);
    }
}
