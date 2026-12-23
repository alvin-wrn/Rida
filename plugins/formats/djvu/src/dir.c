/*
 * The document index: which components there are, where they are, and which of
 * them are pages. Only headers are read here, whatever the size of the file.
 */
#include "djvu.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define MAX_COMPONENTS 65535

static Component *add_component(RidaDoc *d, const char *id, size_t len, char kind) {
    Component c = {k_strndup(id, len), NULL, 0, 0, kind};
    if (kind == 'P') K_PUSH(d->pages, d->npages, d->cpages, d->ncomp);
    K_PUSH(d->comp, d->ncomp, d->ccomp, c);
    return &d->comp[d->ncomp - 1];
}

/* The name comes from the file: it must not lead out of the document's folder. */
static wchar_t *safe_name(const char *s, size_t len) {
    char *name = k_strndup(s, len);
    wchar_t *w = NULL;
    if (*name && !strpbrk(name, ":/\\") && strcmp(name, "..") && strcmp(name, ".")) w = k_utf8_to_wide(name);
    k_free(name);
    return w;
}

static int read_directory(RidaDoc *d, const u8 *p, size_t n, int *bundled) {
    if (n < 3) return 0;
    int version = p[0] & 0x7F, count = k_be16(p + 1);
    const u8 *offsets = p + 3;
    *bundled = p[0] >> 7;
    size_t at = 3 + (*bundled ? (size_t)count * 4 : 0);
    if (at > n || !count) return 0;
    KBuf b = {0};
    bzz_decode(p + at, n - at, &b, (size_t)1 << 26); /* on damage, as far as it goes */
    if (b.len < (size_t)count * 4) {
        k_buf_free(&b);
        return 0;
    }
    k_buf_cstr(&b);
    const u8 *sizes = b.data, *flags = b.data + (size_t)count * 3;
    const char *s = (const char *)flags + count, *end = (const char *)b.data + b.len;
    for (int i = 0; i < count; i++) {
        int f = flags[i], has_name, has_title;
        char kind;
        if (version == 0) {
            kind = f & 1 ? 'P' : 'I', has_name = f & 2, has_title = f & 4;
        } else {
            static const char kinds[4] = {'I', 'P', 'T', 'A'};
            kind = (f & 0x3F) < 4 ? kinds[f & 0x3F] : 'I', has_name = f & 0x80, has_title = f & 0x40;
        }
        const char *id = s;
        size_t len = 0;
        if (s < end) len = strlen(s), s += len + 1;
        Component *c = add_component(d, id, len, kind);
        c->size = k_be24(sizes + i * 3);
        if (*bundled) c->offset = k_be32(offsets + i * 4);
        const char *file = id;
        if (has_name && s < end) file = s, s += strlen(s) + 1;
        if (has_title && s < end) s += strlen(s) + 1;
        if (!*bundled) c->file = safe_name(file, strlen(file));
    }
    k_buf_free(&b);
    return d->npages > 0;
}

void doc_free_index(RidaDoc *d) {
    for (int i = 0; i < d->ncomp; i++) k_free(d->comp[i].id), k_free(d->comp[i].file);
    k_free(d->comp), k_free(d->pages), k_free(d->folder), k_free(d->meta);
    d->comp = NULL, d->pages = NULL, d->folder = NULL, d->meta = NULL;
    d->ncomp = d->ccomp = d->npages = d->cpages = 0;
}

/* Without a usable directory: one component per FORM found walking the file.
 * Pages referring to shared data by name will miss it, but the rest shows. */
static void scan_forms(RidaDoc *d, u64 at, u64 end) {
    u8 h[12];
    while (d->ncomp < MAX_COMPONENTS && at + 12 <= end && k_file_read(d->file, at, h, 12) == 12) {
        u64 next = at + 8 + (u64)k_be32(h + 4);
        if (!memcmp(h, "FORM", 4)) {
            char id[16];
            wsprintfA(id, "%d", d->ncomp + 1);
            int page = !memcmp(h + 8, "DJVU", 4);
            if (page || !memcmp(h + 8, "DJVI", 4))
                add_component(d, id, strlen(id), page ? 'P' : 'I')->offset = at;
        }
        at = next + (next & 1);
    }
}

int doc_read_index(RidaDoc *d, const wchar_t *path) {
    u8 h[16];
    u64 size, form = 0;
    if (!(d->file = k_file_open(path))) return RIDA_ERR_IO;
    size = k_file_size(d->file);
    if (k_file_read(d->file, 0, h, 16) != 16) return RIDA_ERR_FORMAT;
    if (!memcmp(h, "AT&T", 4)) form = 4;
    const u8 *t = h + form;
    if (memcmp(t, "FORM", 4)) return RIDA_ERR_FORMAT;
    u64 end = form + 8 + k_be32(t + 4);
    end = K_MIN(end, size);
    if (memcmp(t + 8, "DJVM", 4)) {
        int single = !memcmp(t + 8, "DJVU", 4) || !memcmp(t + 8, "PM44", 4) || !memcmp(t + 8, "BM44", 4);
        if (!single) return RIDA_ERR_FORMAT;
        add_component(d, "", 0, 'P')->offset = form;
    } else {
        u64 at = form + 12, first = 0;
        int bundled = 1, found = 0;
        for (int i = 0; i < 64 && at + 8 <= end; i++) {
            if (k_file_read(d->file, at, h, 8) != 8) break;
            u32 n = k_be32(h + 4);
            if (!memcmp(h, "FORM", 4)) {
                first = at;
                break;
            }
            if (!memcmp(h, "DIRM", 4) && !found) {
                size_t len = (size_t)K_MIN((u64)n, end - at - 8);
                u8 *p = k_try_alloc(len);
                if (!p) return RIDA_ERR_MEMORY;
                len = k_file_read(d->file, at + 8, p, len);
                found = read_directory(d, p, len, &bundled);
                k_free(p);
                if (!found) doc_free_index(d);
            } else if (!memcmp(h, "NAVM", 4)) {
                d->nav_offset = at + 8;
                d->nav_size = (u32)K_MIN((u64)n, end - at - 8);
            }
            at += 8 + (u64)n + (n & 1);
        }
        if (!found && first) scan_forms(d, first, end);
        else if (found && !bundled) {
            const wchar_t *a = wcsrchr(path, L'\\'), *b = wcsrchr(path, L'/'), *cut = !a || (b && b > a) ? b : a;
            size_t len = cut ? (size_t)(cut - path) + 1 : 0;
            d->folder = k_alloc((len + 1) * sizeof(wchar_t));
            memcpy(d->folder, path, len * sizeof(wchar_t));
        }
    }
    if (!d->npages) return RIDA_ERR_FORMAT;
    d->meta = k_alloc((size_t)d->npages * sizeof(PageMeta));
    return RIDA_OK;
}

int doc_find(const RidaDoc *d, const char *id, size_t len) {
    while (len && (u8)id[len - 1] <= ' ') len--; /* some writers terminate or pad the name */
    for (int i = 0; i < d->ncomp; i++)
        if (strlen(d->comp[i].id) == len && !memcmp(d->comp[i].id, id, len)) return i;
    return -1;
}

int doc_page_of(const RidaDoc *d, int comp) {
    for (int i = 0; i < d->npages; i++)
        if (d->pages[i] == comp) return i;
    return -1;
}

/* A file of an indirect document, or the document itself at an offset. */
static KFile *component_file(RidaDoc *d, const Component *c) {
    if (!d->folder) return d->file;
    if (!c->file) return NULL;
    size_t a = wcslen(d->folder), b = wcslen(c->file);
    wchar_t *path = k_alloc((a + b + 1) * sizeof(wchar_t));
    memcpy(path, d->folder, a * sizeof(wchar_t));
    memcpy(path + a, c->file, b * sizeof(wchar_t));
    KFile *f = k_file_open(path);
    k_free(path);
    return f;
}

/* At most `max` bytes from the start of the FORM. */
static u8 *load_form(RidaDoc *d, int comp, size_t max, size_t *size) {
    const Component *c = &d->comp[comp];
    KFile *f = component_file(d, c);
    u8 h[16], *data = NULL;
    u64 at = d->folder ? 0 : c->offset;
    *size = 0;
    if (!f) return NULL;
    if (k_file_read(f, at, h, 16) == 16) {
        if (!memcmp(h, "AT&T", 4)) at += 4, memmove(h, h + 4, 12);
        if (!memcmp(h, "FORM", 4) && at < k_file_size(f)) {
            u64 n = 8 + (u64)k_be32(h + 4);
            n = K_MIN(n, k_file_size(f) - at);
            n = K_MIN(n, (u64)max);
            data = k_try_alloc((size_t)n);
            if (data) *size = k_file_read(f, at, data, (size_t)n);
        }
    }
    if (f != d->file) k_file_close(f);
    return data;
}

u8 *doc_load(RidaDoc *d, int comp, size_t *size) { return load_form(d, comp, 0x7FFFFFFF, size); }

void meta_parse(PageMeta *m, const u8 *d, size_t n) {
    if (n < 4) return;
    m->w = k_be16(d), m->h = k_be16(d + 2);
    if (n >= 8) m->dpi = k_le16(d + 6);
    if (n >= 10) m->turns = (d[9] & 7) == 6 ? 1 : (d[9] & 7) == 2 ? 2 : (d[9] & 7) == 5 ? 3 : 0;
}

/* Pictures without an INFO chunk take their size from the first IW44 chunk. */
static int meta_find(PageMeta *m, const u8 *d, size_t n) {
    Chunks it;
    Chunk c;
    char type[5];
    if (!iff_open(&it, d, n, type)) return 0;
    while (iff_next(&it, &c)) {
        if (!strcmp(c.id, "INFO")) meta_parse(m, c.d, c.n);
        else if ((!strcmp(c.id, "PM44") || !strcmp(c.id, "BM44")) && c.n >= 8 && !m->w) {
            m->w = k_be16(c.d + 4), m->h = k_be16(c.d + 6);
            m->dpi = 100;
        }
        if (m->w && m->h) return 1;
    }
    return 0;
}

int doc_meta(RidaDoc *d, int page) {
    PageMeta *m = &d->meta[page];
    if (m->known) return 1;
    PageMeta t = {0, 0, 0, 0, 0};
    size_t n;
    u8 *data = load_form(d, d->pages[page], 256, &n); /* INFO comes first */
    int ok = data && meta_find(&t, data, n);
    k_free(data);
    if (!ok) {
        memset(&t, 0, sizeof(t));
        data = doc_load(d, d->pages[page], &n);
        ok = data && meta_find(&t, data, n);
        k_free(data);
    }
    if (!ok) return 0;
    if (t.dpi < 25 || t.dpi > 6000) t.dpi = 300;
    /* Racing threads write the same values; `known` is published last. */
    m->w = t.w, m->h = t.h, m->dpi = t.dpi, m->turns = t.turns;
    InterlockedExchange(&m->known, 1);
    return 1;
}
