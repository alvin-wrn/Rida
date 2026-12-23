/*
 * Where add-ons are kept: a folder of the reader's choice, or <data>/addons.
 * Any folder inside with a plugin.json is an add-on, at whatever depth, so they
 * can be arranged in subfolders. What the app installs goes to
 * <kind>s/<id>/<version>; only files it wrote itself are ever deleted.
 */
#ifndef APP_PLACE_H
#define APP_PLACE_H

#include "addons/addons.h"

/* The folder in use. If the chosen one is not there (another drive, a network),
 * the usual one. k_free */
wchar_t *place_root(void);
int place_is_usual(void);
int place_missing(void); /* one was chosen, and it cannot be found */

/* Calls fn for every folder with a plugin.json. Any thread. */
void place_scan(const wchar_t *dir, void (*fn)(const wchar_t *dir, void *user), void *user);

/* After installing: remembers which files came from us. */
void place_sign(const wchar_t *dir, const Addon *a);
/* The add-on in that folder is no longer one. Its files go at the next start,
 * when no DLL can be in use. */
void place_discard(const wchar_t *dir);
void place_clean(void);

/* Copies what is installed to `folder` and uses it from then on; NULL = the usual
 * one. A folder with other things gets a "Rida" inside. In the background. */
void place_change(const wchar_t *folder);
int place_changing(void);

#endif
