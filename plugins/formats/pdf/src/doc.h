/* An open document: objects, streams, cache, page tree. */
#ifndef PDF_DOC_H
#define PDF_DOC_H

#include "kit/draw.h"
#include "kit/io.h"
#include "obj.h"
#include "rida/format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Where an object is, from the cross-reference table. */
typedef enum { X_UNSET, X_FREE, X_PLAIN, X_PACKED } XrefKind;
typedef struct XrefEntry {
    u64 at;     /* X_PLAIN: file offset; X_PACKED: number of the object stream */
    u32 gen;    /* X_PLAIN: generation; X_PACKED: index in the stream */
    u8 kind;
} XrefEntry;

typedef struct Xref {
    XrefEntry *v;
    int n;
    Obj trailer;
} Xref;

typedef struct Crypt Crypt;
typedef struct Cache Cache;
typedef struct Page Page;
typedef struct OptContent OptContent;

typedef struct Doc {
    RidaHost host;
    KFile *file;
    u64 size, base; /* base: junk before the %PDF header */

    SRWLOCK obj_lock;   /* arena, objs */
    KArena arena;       /* every object ever loaded, until close */
    Xref xref;          /* immutable after open */
    const Obj *volatile *objs;

    SRWLOCK repair_lock;
    Xref *volatile repaired; /* table found by scanning, made on demand */

    Crypt *crypt; /* NULL when not encrypted */
    int encrypt_num; /* the Encrypt dictionary itself is never encrypted */
    Cache *cache;
    const Obj *trailer, *catalog, *pages;

    int page_count;
    SRWLOCK page_lock; /* page_table, kids maps */
    Page **page_table;
    float def_w, def_h; /* estimate for pages not yet looked at */
    OptContent *oc;
} Doc;

/* ---- doc.c: loading objects ---- */

int doc_open(const RidaHost *host, const wchar_t *path, const char *password, Doc **out);
void doc_close(Doc *d);
void doc_log(const Doc *d, const char *fmt, ...);

/* Never NULL: missing or damaged objects are null objects. */
const Obj *obj_load(Doc *d, int num);
const Obj *resolve(Doc *d, const Obj *o);
/* A value with references followed. */
const Obj *get(Doc *d, const Obj *dict, const char *key);
const Obj *get2(Doc *d, const Obj *dict, const char *key, const char *short_key);
const Obj *at(Doc *d, const Obj *array, u32 i);
double get_num(Doc *d, const Obj *dict, const char *key, double fallback);
i64 get_int(Doc *d, const Obj *dict, const char *key, i64 fallback);
/* Reads up to `max` numbers of an array; returns how many there were. */
int get_floats(Doc *d, const Obj *array, float *v, int max);
int get_rect(Doc *d, const Obj *array, float r[4]); /* normalised x0 y0 x1 y1 */
int get_matrix(Doc *d, const Obj *array, KMat *m);
char *text_string(const Obj *o); /* PDFDocEncoding, UTF-16 or UTF-8; k_free */

/* ---- xref.c, repair.c ---- */

int xref_read(Doc *d, Xref *x);       /* 0 when unusable */
int xref_repair(Doc *d, Xref *x);     /* by scanning the whole file */
void xref_free(Xref *x);
XrefEntry *xref_slot(Xref *x, i64 num); /* grows the table; NULL if absurd */
/* Parses "N G obj ..." at an offset. *num and *gen may be -1 for "any" and
 * receive what was found. Allocates in `a`. Returns 0 if there is no object. */
int parse_object_at(Doc *d, KArena *a, SRWLOCK *lock, u64 offset, int *num, int *gen, Obj *out);

/* ---- crypt.c ---- */

int crypt_open(Doc *d, const char *password); /* a RidaStatus */
void crypt_free(Crypt *c);
size_t crypt_string(const Crypt *c, int num, int gen, u8 *s, size_t n);
size_t crypt_stream(const Crypt *c, int num, int gen, const char *filter, int is_metadata, u8 *s, size_t n);

/* ---- stream.c ---- */

typedef enum { FILTER_NONE, FILTER_DCT, FILTER_JPX, FILTER_CCITT, FILTER_JBIG2 } ImageFilter;
/* Decodes a stream, appending to `out`. Decoding stops at an image filter,
 * reported in `filter` with its parameters; when `filter` is NULL such streams
 * give nothing. Returns 0 on damage, with whatever could be recovered. */
int stream_decode(Doc *d, const Obj *stream, KBuf *out, size_t limit, ImageFilter *filter, const Obj **parms);

/* filters.c: each appends to `out` and returns 0 on damage. */
int filter_hex(const u8 *s, size_t n, KBuf *out);
int filter_85(const u8 *s, size_t n, KBuf *out);
int filter_runlength(const u8 *s, size_t n, KBuf *out, size_t limit);
int filter_lzw(const u8 *s, size_t n, int early, KBuf *out, size_t limit);
void filter_predictor(KBuf *b, int predictor, int colors, int bpc, int columns);

/* ---- cache.c ---- */

/* Decoded things shared between threads, within a memory budget. Entries are
 * identified by the address of their object, which is stable. */
typedef enum { C_OBJSTM, C_COLORSPACE, C_CONTENT, C_FUNCTION, C_FONT, C_IMAGE, C_KINDS } CacheKind;
typedef struct CacheItem CacheItem;
typedef struct CacheOps {
    /* Runs without any lock. May use the cache only for lower kinds, which is
     * what keeps threads waiting for each other's work free of deadlocks. */
    void *(*load)(Doc *d, const Obj *key, int variant, void *ctx, size_t *size);
    void (*free)(void *value);
} CacheOps;

Cache *cache_new(size_t budget);
void cache_free(Cache *c);
/* Returns the value (possibly NULL when it cannot be loaded). `item` receives
 * a hold that must be given back with cache_release, even for NULL values. */
void *cache_get(Doc *d, CacheKind kind, const Obj *key, int variant, const CacheOps *ops, void *ctx, CacheItem **item);
/* The same, only when already there. */
void *cache_peek(Doc *d, CacheKind kind, const Obj *key, int variant, CacheItem **item);
void cache_release(Doc *d, CacheItem *item);

/* ---- pages.c ---- */

struct Page {
    const Obj *dict, *resources;
    float box[4];     /* visible area in user space */
    int rotate;       /* 0, 90, 180, 270 */
    float w, h;       /* CSS pixels */
    KMat to_css;      /* user space to CSS pixels, y down */
    volatile long group; /* see page_needs_group: 0 not known, 1 no, 2 yes */
};
int pages_open(Doc *d);
/* The page, loading it if needed; NULL if it does not exist. */
const Page *page_get(Doc *d, int index);
const Page *page_known(Doc *d, int index); /* never touches the file */
int page_index(Doc *d, const Obj *ref);    /* -1 if it is not a page */
/* All content streams joined. Release `item`. */
const KBuf *page_content(Doc *d, const Page *p, CacheItem **item);
const KBuf *stream_content(Doc *d, const Obj *stream, CacheItem **item);

/* ---- navigation: outline.c, links.c, dest.c ---- */

typedef struct Dest {
    int page; /* -1 when unknown */
    float y;  /* CSS pixels from the top of the page */
} Dest;
Dest dest_resolve(Doc *d, const Obj *dest);
/* What an action or an entry with /A or /Dest leads to; *uri is k_free'd. */
Dest action_target(Doc *d, const Obj *holder, char **uri);
int outline_walk(Doc *d, RidaOutlineFn fn, void *user);
int links_walk(Doc *d, const Page *p, RidaLinkFn fn, void *user);

/* ---- optcontent.c ---- */

void oc_open(Doc *d);
void oc_free(OptContent *o);
/* Whether something marked with this group or membership shows by default. */
int oc_visible(Doc *d, const Obj *oc_raw);

#endif
