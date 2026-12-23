/* Notices changes in folders as they happen, on a thread of its own. */
#ifndef APP_WATCHER_H
#define APP_WATCHER_H

#include <wchar.h>

/* `changed` runs on the UI thread, once per burst of changes. `matters` runs on
 * the watcher and says if a change in a folder watched with its subfolders is
 * worth it; `edited` is for changes to the contents of what was there. */
void watcher_start(void (*changed)(void *), int (*matters)(const wchar_t *dir, const wchar_t *name, int edited));
/* How long to gather changes before telling. */
void watcher_quiet(int ms);
void watcher_stop(void);
/* Replaces the watched folders. recursive[i] includes subfolders. */
void watcher_set(wchar_t *const *dirs, const int *recursive, int n);

#endif
