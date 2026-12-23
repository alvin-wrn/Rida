/*
 * Loading and caching. Each cached thing is an Entry with its own lock: the
 * first thread to need it loads it while the others wait on that entry only,
 * so the table lock is never held during slow work.
 */
#include "web/env.h"
#include "web/css/hints.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef enum { E_SHEET, E_FONT, E_SIZE, E_IMAGE } Kind;

typedef struct Entry Entry;
struct Entry {
    WebImage image; /* first: web_env_image hands out a pointer to it */
    Entry *next;
    char *url;
    Kind kind;
    SRWLOCK lock;
    int loaded;
    CssSheet *sheet;
    KFont *font;
    /* images, under the table lock */
    int refs;
    u64 used;
    size_t bytes;
};

struct WebEnv {
    WebLoader loader;
    SRWLOCK lock;
    Entry *slots[512];
    size_t image_bytes, image_budget;
    u64 clock;
};

WebEnv *web_env_new(const WebLoader *l, size_t image_budget) {
    WebEnv *e = k_alloc(sizeof(*e));
    k_image_use_webp();
    e->loader = *l;
    e->image_budget = image_budget;
    InitializeSRWLock(&e->lock);
    return e;
}

static void drop_image(Entry *n) {
    k_image_free(n->image.raster);
    web_doc_free(n->image.svg);
    memset(&n->image, 0, sizeof(n->image));
    n->loaded = 0;
    n->bytes = 0;
}

void web_env_free(WebEnv *e) {
    if (!e) return;
    for (int i = 0; i < K_COUNT(e->slots); i++) {
        for (Entry *n = e->slots[i], *next; n; n = next) {
            next = n->next;
            css_sheet_free(n->sheet);
            k_font_free(n->font);
            drop_image(n);
            k_free(n->url);
            k_free(n);
        }
    }
    k_free(e);
}

/* Returns the entry with its lock held and one more reference. */
static Entry *acquire(WebEnv *e, Kind kind, const char *url) {
    Entry **slot = &e->slots[(web_name_hash(url, strlen(url)) + (u32)kind * 7) % K_COUNT(e->slots)], *n;
    AcquireSRWLockExclusive(&e->lock);
    for (n = *slot; n; n = n->next)
        if (n->kind == kind && !strcmp(n->url, url)) break;
    if (!n) {
        n = k_alloc(sizeof(*n));
        n->url = k_strdup(url);
        n->kind = kind;
        InitializeSRWLock(&n->lock);
        n->next = *slot;
        *slot = n;
    }
    n->refs++;
    n->used = ++e->clock;
    ReleaseSRWLockExclusive(&e->lock);
    AcquireSRWLockExclusive(&n->lock);
    return n;
}

/* ---- raw bytes ----------------------------------------------------------- */

static int hex(int c) {
    return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

static u8 *data_url(const char *s, size_t *size) {
    const char *comma = strchr(s, ',');
    KBuf b = {0};
    if (!comma) return NULL;
    int base64 = 0;
    for (const char *q = s; q + 6 < comma + 1; q++) base64 |= !k_strnicmp(q, "base64", 6);
    u32 acc = 0;
    int bits = 0;
    for (const char *q = comma + 1; *q; q++) {
        int c = (u8)*q;
        if (c == '%' && hex(q[1]) >= 0 && hex(q[2]) >= 0) {
            c = hex(q[1]) << 4 | hex(q[2]);
            q += 2;
        }
        if (!base64) {
            k_buf_byte(&b, (u8)c);
            continue;
        }
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
              : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (v < 0) continue;
        acc = acc << 6 | (u32)v;
        bits += 6;
        if (bits >= 8) bits -= 8, k_buf_byte(&b, (u8)(acc >> bits));
    }
    *size = b.len;
    return (u8 *)k_buf_cstr(&b);
}

u8 *web_env_load(WebEnv *e, const char *url, size_t *size) {
    *size = 0;
    if (!url || !*url) return NULL;
    if (!k_strnicmp(url, "data:", 5)) return data_url(url + 5, size);
    if (web_url_external(url)) return NULL; /* books do not get to use the network */
    char *path = k_strdup(url), *frag = strchr(path, '#');
    if (frag) *frag = 0;
    u8 *d = e->loader.load ? e->loader.load(e->loader.ctx, path, size) : NULL;
    k_free(path);
    return d;
}

/* ---- sheets and fonts ------------------------------------------------------ */

const CssSheet *web_env_sheet(WebEnv *e, const char *url) {
    Entry *n = acquire(e, E_SHEET, url);
    if (!n->loaded) {
        size_t size, m;
        u8 *d = web_env_load(e, url, &size);
        if (d) {
            char *u = web_to_utf8(d, size, &m);
            n->sheet = css_sheet_parse(u ? u : (char *)d, u ? m : size, url);
            k_free(u);
        }
        k_free(d);
        n->loaded = 1;
    }
    ReleaseSRWLockExclusive(&n->lock);
    return n->sheet;
}

const CssSheet *web_env_default_sheet(WebEnv *e, const char *css) {
    char key[40] = "ua:";
    u64 h = k_hash(css, strlen(css), 0);
    for (int i = 0; i < 16; i++) key[3 + i] = "0123456789abcdef"[h >> (60 - i * 4) & 15];
    Entry *n = acquire(e, E_SHEET, key);
    if (!n->loaded) {
        n->sheet = css_sheet_parse(css, strlen(css), "");
        n->loaded = 1;
    }
    ReleaseSRWLockExclusive(&n->lock);
    return n->sheet;
}

KFont *web_env_font(WebEnv *e, const char *url) {
    Entry *n = acquire(e, E_FONT, url);
    if (!n->loaded) {
        size_t size;
        u8 *d = web_env_load(e, url, &size);
        if (d) n->font = k_font_open(d, size, 0, 0);
        k_free(d);
        n->loaded = 1;
    }
    ReleaseSRWLockExclusive(&n->lock);
    return n->font;
}

/* ---- images ------------------------------------------------------------------ */

static int is_svg(const char *url, const u8 *d, size_t n) {
    if (k_ends_with_i(url, ".svg") || !k_strnicmp(url, "data:image/svg", 14)) return 1;
    size_t i = 0;
    while (i < n && i < 1024 && d[i] <= ' ') i++;
    if (i >= n || d[i] != '<') return 0;
    for (; i + 4 < n && i < 2048; i++)
        if (!memcmp(d + i, "<svg", 4)) return 1;
    return 0;
}

static WebDoc *open_svg(WebEnv *e, const char *url, const u8 *d, size_t n) {
    WebView v = {0};
    v.width = 300;
    v.height = 150;
    v.font_scale = 1;
    v.fg = 0xFF000000;
    v.bg = 0xFFFFFFFF;
    v.link = 0xFF0000EE;
    v.fixed = 2; /* shrink to the root <svg> */
    return web_doc_open(e, url, d, n, &v);
}

int web_env_image_size(WebEnv *e, const char *url, float *w, float *h) {
    Entry *n = acquire(e, E_SIZE, url);
    if (!n->loaded) {
        size_t size;
        int iw = 0, ih = 0;
        u8 *d = web_env_load(e, url, &size);
        if (d && k_image_probe(d, size, &iw, &ih)) {
            n->image.w = (float)iw;
            n->image.h = (float)ih;
        } else if (d && is_svg(url, d, size)) {
            WebDoc *s = open_svg(e, url, d, size);
            web_doc_size(s, &n->image.w, &n->image.h);
            web_doc_free(s);
        }
        k_free(d);
        n->loaded = 1;
    }
    *w = n->image.w;
    *h = n->image.h;
    ReleaseSRWLockExclusive(&n->lock);
    return *w > 0 && *h > 0;
}

static void evict(WebEnv *e) { /* table lock held */
    while (e->image_bytes > e->image_budget) {
        Entry *old = NULL;
        for (int i = 0; i < K_COUNT(e->slots); i++)
            for (Entry *n = e->slots[i]; n; n = n->next)
                if (n->kind == E_IMAGE && !n->refs && n->bytes && (!old || n->used < old->used)) old = n;
        if (!old) return;
        e->image_bytes -= old->bytes;
        drop_image(old);
    }
}

const WebImage *web_env_image(WebEnv *e, const char *url) {
    Entry *n = acquire(e, E_IMAGE, url);
    if (!n->loaded) {
        size_t size, bytes = 0;
        u8 *d = web_env_load(e, url, &size);
        if (d && is_svg(url, d, size)) {
            n->image.svg = open_svg(e, url, d, size);
            web_doc_size(n->image.svg, &n->image.w, &n->image.h);
            bytes = web_doc_memory(n->image.svg);
        } else if (d && (n->image.raster = k_image_decode(d, size)) != NULL) {
            n->image.w = (float)n->image.raster->w;
            n->image.h = (float)n->image.raster->h;
            /* a third more for the reduced copies drawing makes */
            bytes = (size_t)n->image.raster->w * (size_t)n->image.raster->h * 16 / 3;
        }
        k_free(d);
        n->loaded = 1;
        AcquireSRWLockExclusive(&e->lock);
        n->bytes = bytes;
        e->image_bytes += bytes;
        evict(e); /* cannot take this one: it is referenced */
        ReleaseSRWLockExclusive(&e->lock);
    }
    ReleaseSRWLockExclusive(&n->lock);
    if (n->image.raster || n->image.svg) return &n->image;
    web_env_image_release(e, &n->image);
    return NULL;
}

void web_env_image_release(WebEnv *e, const WebImage *im) {
    Entry *n = (Entry *)(void *)im;
    if (!im) return;
    AcquireSRWLockExclusive(&e->lock);
    n->refs--;
    evict(e);
    ReleaseSRWLockExclusive(&e->lock);
}
