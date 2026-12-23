/* Goes through folders looking for documents, several at a time. */
#ifndef APP_WALK_H
#define APP_WALK_H

#include "kit/base.h"

#include <wchar.h>

typedef struct FoundFile {
    const wchar_t *dir, *name;
    const char *ext;
    u64 size, modified;
    int cloud; /* only its name is on this computer: reading it would download it */
} FoundFile;

/* Blocking, for workers. `found` is called from several threads, never two at
 * once. Hidden and excluded folders are skipped, and shortcuts to other folders
 * too, so nothing is seen twice. Returns the number of folders visited. */
/* `rules` 0 looks into excluded folders too. */
long walk_documents(wchar_t *const *dirs, int n, int rules, void (*found)(void *user, const FoundFile *f), void *user, volatile long *cancel);

#endif
