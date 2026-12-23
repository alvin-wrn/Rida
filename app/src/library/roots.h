/*
 * Which folders the library looks into. Some are included and some excluded,
 * and exclusion always wins: over the same folder, and over anything inside.
 * Lists are changed on the UI thread; asking about a path is for any thread.
 */
#ifndef APP_ROOTS_H
#define APP_ROOTS_H

#include <wchar.h>

typedef enum { ROOT_IN, ROOT_OUT, ROOT_KINDS } RootKind;

void roots_load(void);
int roots_count(RootKind k);
const wchar_t *roots_at(RootKind k, int i);
int roots_find(RootKind k, const wchar_t *dir); /* that very folder: index or -1 */
/* They save the change, but it is library_roots_changed that acts on it. */
int roots_add(RootKind k, const wchar_t *dir);
void roots_remove(RootKind k, int i);

/* Every drive of this computer. The first time, the folders of Windows and of
 * the programs are put among the excluded ones, where the reader sees them. */
int roots_whole(void);
void roots_set_whole(int on);

int path_inside(const wchar_t *path, const wchar_t *dir); /* or the same */
int roots_excluded(const wchar_t *path);
int roots_included(const wchar_t *path); /* whether or not it is excluded too */

/* Where to start looking, without repeating what is inside another. Returns how
 * many; each is freed with k_free. */
int roots_starts(wchar_t **out, int max);

#endif
