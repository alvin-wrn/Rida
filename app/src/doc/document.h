/*
 * An open document, shared between the UI and the workers.
 *
 * Reference counted: whoever holds a job on it holds a reference, and the last
 * one closes it, on whatever thread that happens. `lock` is taken shared to use
 * the plugin and exclusive only to change the layout, as the ABI requires.
 */
#ifndef APP_DOCUMENT_H
#define APP_DOCUMENT_H

#include "kit/base.h"
#include "rida/format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Document {
    volatile LONG refs;
    wchar_t *path;
    const RidaFormat *f;
    RidaDoc *d;
    SRWLOCK lock;
    volatile LONG epoch; /* layout version: results from another one are stale */
    u64 size, modified;
} Document;

/* Blocking: workers only. */
Document *document_open(const wchar_t *path, const char *password, const RidaLayout *l, int *status);
/* How many pages there really are. Some formats only guess until they are laid
 * out, which this does: page_count alone could leave the last ones out. */
int document_pages(Document *d);
void document_ref(Document *d);
void document_unref(Document *d); /* may close: avoid on the UI thread for big files */
void document_release_later(Document *d);
int document_file_stamp(const wchar_t *path, u64 *size, u64 *modified);

#endif
