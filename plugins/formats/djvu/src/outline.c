/* The document outline (NAVM) and the page references it shares with links. */
#include "djvu.h"

static int to_int(const char *s, const char *end, int *out) {
    int v = 0;
    if (s == end) return 0;
    for (; s < end; s++) {
        if (*s < '0' || *s > '9' || v > 1000000) return 0;
        v = v * 10 + *s - '0';
    }
    *out = v;
    return 1;
}

int djvu_resolve(const RidaDoc *d, const char *url, int from) {
    int v;
    if (*url != '#') return -1;
    const char *s = url + 1, *end = s + strcspn(s, "?");
    if ((*s == '+' || *s == '-') && to_int(s + 1, end, &v)) {
        v = *s == '+' ? from + v : from - v;
        return K_CLAMP(v, 0, d->npages - 1);
    }
    int comp = doc_find(d, s, (size_t)(end - s));
    if (comp >= 0) return doc_page_of(d, comp);
    if (to_int(s, end, &v) && v >= 1 && v <= d->npages) return v - 1;
    return -1;
}

typedef struct Nav {
    const u8 *p, *end;
    RidaDoc *d;
    RidaOutlineFn fn;
    void *user;
    int left; /* entries announced for the whole tree */
} Nav;

static char *nav_string(Nav *v) {
    if (v->end - v->p < 3) return NULL;
    size_t n = k_be24(v->p);
    v->p += 3;
    if (n > (size_t)(v->end - v->p)) return NULL;
    char *s = k_strndup((const char *)v->p, n);
    v->p += n;
    return s;
}

/* An entry and its children. Returns 0 to stop everything. */
static int nav_entry(Nav *v, int level) {
    if (v->left-- <= 0 || v->p >= v->end || level > 64) return 0;
    int children = *v->p++;
    char *title = nav_string(v), *url = title ? nav_string(v) : NULL;
    int ok = url != NULL;
    if (ok) {
        RidaOutlineItem it = {title, level, djvu_resolve(v->d, url, 0), 0};
        ok = v->fn(v->user, &it);
    }
    k_free(title), k_free(url);
    while (ok && children--) ok = nav_entry(v, level + 1);
    return ok;
}

int djvu_outline(RidaDoc *d, RidaOutlineFn fn, void *user) {
    if (!d->nav_size) return RIDA_OK;
    u8 *data = k_try_alloc(d->nav_size);
    if (!data) return RIDA_ERR_MEMORY;
    size_t n = k_file_read(d->file, d->nav_offset, data, d->nav_size);
    KBuf b = {0};
    bzz_decode(data, n, &b, (size_t)1 << 26);
    k_free(data);
    if (b.len > 2) {
        Nav v = {b.data + 2, b.data + b.len, d, fn, user, k_be16(b.data)};
        while (nav_entry(&v, 0)) {}
    }
    k_buf_free(&b);
    return RIDA_OK;
}
