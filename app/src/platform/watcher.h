/* Notices changes in folders as they happen, on a thread of its own. */
#ifndef APP_WATCHER_H
#define APP_WATCHER_H

#include <wchar.h>

/* `changed` runs on the UI thread, once per burst of changes. */
void watcher_start(void (*changed)(void *));
void watcher_stop(void);
/* Replaces the watched folders. recursive[i] includes subfolders. */
void watcher_set(wchar_t *const *dirs, const int *recursive, int n);

#endif
