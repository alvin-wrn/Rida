/* Internal interfaces of the DjVu plugin. */
#ifndef DJVU_H
#define DJVU_H

#include "kit/base.h"
#include "kit/io.h"
#include "rida/format.h"

/* ---- IFF chunks (iff.c) ---- */

typedef struct Chunk {
    char id[5];
    const u8 *d;
    size_t n;
} Chunk;
typedef struct Chunks { const u8 *p, *end; } Chunks;

/* `d` is a whole FORM, header included, with or without the AT&T prefix. Writes
 * its type ("DJVU", "DJVI"...); 0 if it is not a FORM. */
int iff_open(Chunks *it, const u8 *d, size_t n, char type[5]);
int iff_next(Chunks *it, Chunk *c); /* clamps chunks that overrun the form */

/* ---- codecs ---- */

/* bzz.c. Appends the output; 0 on damage or above `limit`. */
int bzz_decode(const u8 *d, size_t n, KBuf *out, size_t limit);

/* jb2.c */
typedef struct Jb2Shape {
    int w, h;
    int left, right, bottom, top; /* of the ink, inclusive, y upwards */
    const u8 *bits;               /* packed, top row first */
} Jb2Shape;
typedef struct Jb2Blit { int shape, x, bottom; } Jb2Blit;
typedef struct Jb2 {
    int w, h; /* 0 in a dictionary */
    Jb2Shape *shapes;
    int nshapes, cshapes;
    int *library; /* shapes that others may refer to */
    int nlibrary, clibrary;
    Jb2Blit *blits;
    int nblits, cblits;
    int damaged;
    KArena arena;
    struct Jb2 *parent; /* owned: a dictionary whose pixels are borrowed */
} Jb2;
/* Always returns an object. It borrows the pixels of `dict` (may be NULL). */
Jb2 *jb2_decode(const u8 *d, size_t n, const Jb2 *dict, const volatile long *cancel);
void jb2_free(Jb2 *o);
size_t jb2_size(const Jb2 *o);
void jb2_stamp(u8 *dst, size_t stride, int w, int h, const Jb2Shape *p, int x, int y);

/* An opaque picture covering the page from its bottom left corner, each pixel
 * being `red` x `red` pixels of the page. */
typedef struct Pix {
    int w, h, red;
    u32 *px;
} Pix;

/* iw44.c: a wavelet picture arrives in several chunks, each a refinement. */
typedef struct Iw Iw;
Iw *iw_new(void);
void iw_free(Iw *o);
int iw_chunk(Iw *o, const u8 *d, size_t n, const volatile long *cancel); /* 0 = damaged, stop feeding */
int iw_image(Iw *o, Pix *out); /* sets w, h and px */

/* ---- document ---- */

typedef struct Component {
    char *id;
    wchar_t *file; /* indirect documents: name relative to the index */
    u64 offset;
    u32 size; /* 0 = unknown */
    char kind; /* 'P'age, 'I'nclude, 'A'nnotations, 'T'humbnails */
} Component;

typedef struct PageMeta {
    int w, h, dpi; /* before rotation */
    int turns;     /* quarter turns counterclockwise */
    volatile long known;
} PageMeta;

typedef struct Cache Cache;

struct RidaDoc {
    KFile *file;
    wchar_t *folder; /* of the index, for indirect documents; NULL if bundled */
    Component *comp;
    int ncomp, ccomp;
    int *pages; /* component of each page */
    int npages, cpages;
    PageMeta *meta;
    u64 nav_offset;
    u32 nav_size;
    Cache *cache;
};

/* dir.c */
int doc_read_index(RidaDoc *d, const wchar_t *path); /* RidaStatus */
void doc_free_index(RidaDoc *d);
int doc_find(const RidaDoc *d, const char *id, size_t len); /* component, or -1 */
int doc_page_of(const RidaDoc *d, int comp);                /* or -1 */
u8 *doc_load(RidaDoc *d, int comp, size_t *size);           /* the whole FORM */
int doc_meta(RidaDoc *d, int page);                         /* reads INFO if still unknown */
void meta_parse(PageMeta *m, const u8 *d, size_t n);

/* geom.c: a box in page pixels, y upwards from the bottom, to CSS pixels. */
typedef struct Box { float x, y, w, h; } Box;
Box page_box(const PageMeta *m, double x0, double y0, double x1, double y1);
void page_css_size(const PageMeta *m, float *w, float *h);

/* cache.c: decoded objects by key, each built once however many threads ask. */
typedef struct CacheOps {
    void *(*load)(RidaDoc *d, int key, const volatile long *cancel, size_t *cost); /* NULL = failed */
    void (*unload)(void *value);
} CacheOps;
Cache *cache_new(size_t budget);
void cache_free(Cache *c);
/* NULL if loading failed or `cancel` was set. Give back with cache_release. */
void *cache_get(Cache *c, RidaDoc *d, const CacheOps *ops, int key, const volatile long *cancel);
void cache_release(Cache *c, void *value);

/* page.c */
typedef struct Page {
    int w, h;
    u8 *mask; /* packed, 1 = foreground; rows padded to 8 bytes; NULL = none */
    size_t stride;
    Pix bg, fg;     /* px NULL = none */
    u16 *ink;       /* per page pixel, index into palette; only with several colours */
    u32 *palette;
    int ncolors;
} Page;
extern const CacheOps page_ops;

/* render.c. Device pixel (i, j) covers page pixels from (x0 + i * step, ...),
 * y downwards. Keeps what `px` had where the page is transparent. */
void page_paint(const Page *p, double x0, double y0, double step, int w, int h, u32 *px, int stride,
                const volatile long *cancel);

/* text.c, anno.c, outline.c */
int djvu_text(RidaDoc *d, int page, RidaTextFn fn, void *user);
int djvu_links(RidaDoc *d, int page, RidaLinkFn fn, void *user);
int djvu_outline(RidaDoc *d, RidaOutlineFn fn, void *user);
int djvu_metadata(RidaDoc *d, const char *key, char *buf, int size);
/* "#12", "#+1", "#name" -> page, or -1. `from` is the page with the link. */
int djvu_resolve(const RidaDoc *d, const char *url, int from);

/* The payload of a chunk that may be BZZ compressed ("ANTz", "TXTz"). */
int chunk_payload(const Chunk *c, KBuf *out);

#endif
