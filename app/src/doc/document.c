#include "doc/document.h"

#include "addons/formats.h"
#include "core/jobs.h"
#include "core/paths.h"

int document_file_stamp(const wchar_t *path, u64 *size, u64 *modified) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return 0;
    *size = (u64)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    *modified = (u64)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return 1;
}

Document *document_open(const wchar_t *path, const char *password, const RidaLayout *l, int *status) {
    char ext[16];
    u64 size, modified;
    path_extension(path, ext, sizeof(ext));
    if (!document_file_stamp(path, &size, &modified)) {
        *status = RIDA_ERR_IO;
        return NULL;
    }
    const RidaFormat *f = format_for(ext);
    RidaDoc *rd = NULL;
    if (!f) {
        *status = -1;
        return NULL;
    }
    *status = f->open(format_host(), path, password, l, &rd);
    if (*status != RIDA_OK) return NULL;
    Document *d = k_alloc(sizeof(*d));
    d->refs = 1;
    d->path = path_dup(path);
    d->f = f;
    d->d = rd;
    d->size = size;
    d->modified = modified;
    InitializeSRWLock(&d->lock);
    return d;
}

int document_pages(Document *d) {
    RidaPageInfo p = {0, 0, 0};
    AcquireSRWLockShared(&d->lock);
    if (!(d->f->flags & RIDA_FORMAT_REFLOW) && d->f->prepare_page && d->f->page_info(d->d, 0, &p) == RIDA_OK && (p.flags & RIDA_PAGE_ESTIMATED)) d->f->prepare_page(d->d, 0);
    int n = d->f->page_count(d->d);
    ReleaseSRWLockShared(&d->lock);
    return n;
}

void document_ref(Document *d) { InterlockedIncrement(&d->refs); }

void document_unref(Document *d) {
    if (!d || InterlockedDecrement(&d->refs)) return;
    d->f->close(d->d);
    k_free(d->path);
    k_free(d);
}

static void unref(void *d) { document_unref(d); }

void document_release_later(Document *d) {
    if (d) job_run(JOB_SOON, unref, NULL, d);
}
