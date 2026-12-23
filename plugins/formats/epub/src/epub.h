/* EPUB 2 and 3: what the files of this plugin share. */
#ifndef EPUB_H
#define EPUB_H

#include "kit/io.h"
#include "rida/format.h"
#include "web/web.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef enum { CIPHER_NONE, CIPHER_IDPF, CIPHER_ADOBE, CIPHER_UNKNOWN } Cipher;

typedef struct Item {
    const char *id, *href, *type, *properties, *fallback; /* href: path inside the book */
    int entry;  /* in the archive, -1 = missing */
} Item;

typedef struct Anchor { const char *id; float y; } Anchor;

/* One document of the spine: a page for the application. */
typedef struct Chapter {
    const Item *item;
    int fixed;          /* pre-paginated */
    int size;           /* bytes, for estimates */
    SRWLOCK lock;       /* held while it is being laid out */
    /* the rest is under EpubDoc.lock */
    WebDoc *doc;
    int refs;
    u64 used;
    size_t bytes;
    /* outlive the document, until the layout changes */
    int exact;
    float height, scale; /* scale: fixed pages shrunk to the layout width */
    KArena anchor_mem;
    Anchor *anchors;
    int nanchors, canchors;
} Chapter;

typedef struct Outline { const char *title, *href; int level; } Outline;

struct RidaDoc {
    RidaHost host;
    KZip *zip;
    KArena arena;       /* everything read from the package document */
    Item *items;
    int nitems, citems;
    Cipher *cipher;     /* per archive entry */
    u8 idpf_key[20], adobe_key[16];
    int has_adobe_key;
    Chapter *chapters;
    int nchapters;
    const char *nav, *ncx;
    const char *title, *author, *series, *publisher, *date, *language, *subject, *description;
    int fixed, rtl;     /* rendition:layout, page-progression-direction */

    SRWLOCK lock;
    WebEnv *env;
    RidaLayout layout;
    char *font_family;
    size_t bytes;
    u64 clock;
    float fixed_ratio;  /* height / width of the last fixed page seen */

    INIT_ONCE toc_once;
    Outline *toc;
    int ntoc, ctoc;
};

/* package.c: fills everything but the layout. Returns a RidaStatus. */
int epub_open_package(RidaDoc *d);
u8 *epub_load(RidaDoc *d, const char *path, size_t *size); /* also decodes obfuscated fonts */
int epub_find_chapter(const RidaDoc *d, const char *href);  /* fragment ignored; -1 */

/* obfuscation.c */
void epub_idpf_key(const char *unique_id, u8 key[20]);
int epub_adobe_key(const char *uuid, u8 key[16]);
void epub_deobfuscate(u8 *data, size_t n, const u8 *key, int key_size, size_t limit);

/* toc.c */
void epub_read_toc(RidaDoc *d);

/* chapter.c */
Chapter *epub_chapter(RidaDoc *d, int i);   /* laid out; release it */
void epub_chapter_release(RidaDoc *d, Chapter *c);
float epub_estimate(RidaDoc *d, const Chapter *c);
void epub_forget_layout(RidaDoc *d);
int epub_anchor(RidaDoc *d, int chapter, const char *id, float *y); /* 0 = not known yet */

#endif
