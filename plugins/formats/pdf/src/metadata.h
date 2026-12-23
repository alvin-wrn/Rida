/* Title, author and the like. */
#ifndef PDF_METADATA_H
#define PDF_METADATA_H

#include "doc.h"

/* Keys as in the format ABI. Returns the length written, 0 when unknown. */
int metadata_get(Doc *d, const char *key, char *buf, int size);

#endif
