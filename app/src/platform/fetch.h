/* Reads a resource from the web or, for development, from a local folder. */
#ifndef APP_FETCH_H
#define APP_FETCH_H

#include "kit/base.h"

/* Blocking: workers only. `received` (optional) counts bytes as they arrive.
 * Only https is accepted, except towards this same machine. */
int fetch(const char *location, KBuf *out, size_t limit, volatile long *received);

/* Resolves `ref` against the folder of `base`; absolute URLs are kept. */
char *fetch_resolve(const char *base, const char *ref);

#endif
