#include "addons/formats.h"

#include "addons/addons.h"
#include "core/log.h"
#include "core/paths.h"
#include "platform/defaults.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Entry {
    char ext[16], id[64], name[64];
    wchar_t *dll;
} Entry;

/* DLLs are never unloaded: documents and covers may still be using them. */
typedef struct Loaded {
    wchar_t *dll;
    const RidaFormat *format;
} Loaded;

static SRWLOCK lock = SRWLOCK_INIT;
static Entry entries[128];
static int count;
static Loaded loaded[64];
static int nloaded;

static void host_log(void *ctx, const char *s) {
    (void)ctx;
    app_log("format: %s", s);
}

const RidaHost *format_host(void) {
    static const RidaHost host = {RIDA_FORMAT_ABI, sizeof(RidaHost), NULL, host_log};
    return &host;
}

void formats_update(void) {
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < count; i++) k_free(entries[i].dll);
    count = 0;
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        if (a->kind != ADDON_FORMAT || !addon_enabled(a)) continue;
        wchar_t *dir = addon_dir(a);
        for (int k = 0; k < a->nextensions && count < K_COUNT(entries); k++) {
            Entry *e = &entries[count++];
            k_strlcpy(e->ext, a->extensions[k], sizeof(e->ext));
            k_strlcpy(e->id, a->id, sizeof(e->id));
            k_strlcpy(e->name, a->name, sizeof(e->name));
            e->dll = path_join_utf8(dir, a->entry);
        }
        k_free(dir);
    }
    ReleaseSRWLockExclusive(&lock);
    defaults_formats_changed();
}

static const Entry *find(const char *ext) {
    for (int i = 0; i < count; i++)
        if (!k_stricmp(entries[i].ext, ext)) return &entries[i];
    return NULL;
}

int format_knows(const char *ext) {
    AcquireSRWLockShared(&lock);
    int r = *ext && find(ext);
    ReleaseSRWLockShared(&lock);
    return r;
}

void format_label(const char *ext, char *out, int size) {
    AcquireSRWLockShared(&lock);
    const Entry *e = find(ext);
    k_strlcpy(out, e ? e->name : "", (size_t)size);
    ReleaseSRWLockShared(&lock);
}

static const RidaFormat *load(const Entry *e) {
    for (int i = 0; i < nloaded; i++)
        if (!wcscmp(loaded[i].dll, e->dll)) return loaded[i].format;
    /* only system folders are searched for what the DLL itself imports */
    HMODULE m = LoadLibraryExW(e->dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    RidaFormatEntry entry = m ? (RidaFormatEntry)(void (*)(void))GetProcAddress(m, RIDA_FORMAT_ENTRY_NAME) : NULL;
    const RidaFormat *f = entry ? entry(RIDA_FORMAT_ABI) : NULL;
    if (f && (f->abi != RIDA_FORMAT_ABI || f->struct_size < sizeof(RidaFormat) || !f->id || strcmp(f->id, e->id))) f = NULL;
    app_log("format %s: %s", e->id, f ? "loaded" : "not usable");
    if (nloaded < K_COUNT(loaded)) {
        loaded[nloaded].dll = path_dup(e->dll);
        loaded[nloaded++].format = f;
    }
    return f;
}

const RidaFormat *format_for(const char *ext) {
    AcquireSRWLockExclusive(&lock);
    const Entry *e = find(ext);
    const RidaFormat *f = e ? load(e) : NULL;
    ReleaseSRWLockExclusive(&lock);
    return f;
}
