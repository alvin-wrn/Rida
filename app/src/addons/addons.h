/*
 * Add-ons: everything that can be installed. A kind is a folder in the
 * repository, a "type" in the manifest and a section of its own in the app.
 *
 * On disk they are folders with a plugin.json: see place.h for where.
 *
 * UI thread only, except where noted.
 */
#ifndef APP_ADDONS_H
#define APP_ADDONS_H

#include "kit/io.h"

typedef enum { ADDON_FORMAT, ADDON_THEME, ADDON_LANGUAGE, ADDON_EXTENSION, ADDON_KINDS } AddonKind;

typedef struct AddonFile {
    const char *path, *url, *sha256;
    double size;
} AddonFile;

typedef struct Addon {
    AddonKind kind;
    const char *id, *name, *version, *author, *icon, *entry, *readme;
    const KJson *json;
    const char *extensions[24];
    int nextensions;
    u32 preview[5]; /* themes: window, surface, text, accent, paper */
    AddonFile files[24];
    int nfiles;
    double size;

    /* installation in progress (catalog entries) */
    int busy;
    volatile long received;
} Addon;

/* Returns the text in the current language ("description": "..." or {"en":..}). */
const char *addon_description(const Addon *a);
const char *addon_kind_icon(AddonKind kind);
const char *addon_kind_id(AddonKind kind); /* "format", as in the manifest */

/* ---- installed ---- */

void addons_load(void);
void addons_reload(void); /* reads the folder again */
int addons_count(void);
const Addon *addons_at(int i);
const Addon *addons_find(const char *id);
int addons_count_kind(AddonKind kind); /* those switched on */
/* Where it is, or where one of the catalog has to go. k_free */
wchar_t *addon_dir(const Addon *a);
/* Formats and extensions can be switched off without removing them. The last
 * format stays on: returns 0 and does nothing. */
int addon_enabled(const Addon *a);
int addon_enable(const char *id, int on);
/* The last language, theme or format stays: returns 0 and does nothing. When
 * the one in use goes, another installed one takes its place. */
int addon_remove(const char *id);
/* Applies the language or theme, and remembers it. */
int addon_use(const char *id);
int addon_in_use(const Addon *a);
/* Language and theme: whether one is applied. */
int addon_chosen(AddonKind kind);
/* Goes up whenever the installed set changes. */
u32 addons_generation(void);

/* ---- catalog (catalog.c) ---- */

typedef enum { CATALOG_IDLE, CATALOG_LOADING, CATALOG_READY, CATALOG_ERROR } CatalogState;
void catalog_location(const char *url_or_folder); /* NULL = official */
void catalog_refresh(void);
CatalogState catalog_state(void);
int catalog_count(void);
Addon *catalog_at(int i);
Addon *catalog_find(const char *id);
/* -1 older, 0 same, 1 newer than b */
int version_compare(const char *a, const char *b);
/* Downloads, checks the SHA-256 of every file and registers the add-on. `use`
 * applies it when it is a language or a theme. */
void catalog_install(Addon *a, int use);
int catalog_busy(void);
/* Every frame: if the language in use lacks texts and there is a newer one,
 * it is installed. */
void catalog_follow_language(void);
/* First run: reads the texts in the language of Windows without installing it,
 * to have words to ask with. */
void catalog_borrow_language(void);
/* The one that suits this computer best; NULL if there is none. */
Addon *catalog_own_language(void);
/* Text of the presentation page: NULL while loading, "" if there is none. */
const char *catalog_readme(Addon *a);
const char *catalog_readme_base(const Addon *a);

/* ---- used by both ---- */

int addon_parse(Addon *out, KArena *arena, const KJson *json);
int addon_register(const Addon *from_catalog, const wchar_t *dir);

#endif
