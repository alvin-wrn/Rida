/*
 * Rīdā format plugin ABI.
 *
 * A format plugin is a DLL exporting one function, `rida_format_entry`, that
 * returns a table of functions. The application knows nothing about any file
 * format: everything it can read comes through this table.
 *
 * Units      Page sizes and coordinates are CSS pixels (1/96 inch), y down.
 * Pixels     32-bit 0xAARRGGBB, premultiplied, little endian (BGRA in memory).
 * Strings    UTF-8, except file paths, which are UTF-16.
 *
 * Threading  Every function taking a RidaDoc may be called from several
 *            threads at once, EXCEPT set_layout and close: the host guarantees
 *            nothing else is running on that document during those two.
 * Blocking   page_count and page_info are called from the UI thread. They must
 *            return immediately, with an estimate when the truth is not known.
 */
#ifndef RIDA_FORMAT_H
#define RIDA_FORMAT_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RIDA_FORMAT_ABI 1u

typedef enum RidaStatus {
    RIDA_OK = 0,
    RIDA_ERR_IO,
    RIDA_ERR_FORMAT,      /* damaged, or not this format at all */
    RIDA_ERR_PASSWORD,    /* encrypted: a (different) password is required */
    RIDA_ERR_UNSUPPORTED, /* valid file, feature not implemented */
    RIDA_ERR_MEMORY,
    RIDA_ERR_CANCELLED
} RidaStatus;

typedef struct RidaDoc RidaDoc; /* opaque, defined by each plugin */

typedef struct RidaHost {
    uint32_t abi;
    uint32_t struct_size;
    void *ctx;
    /* Diagnostic line. Never shown to the reader as an error. */
    void (*log)(void *ctx, const char *utf8);
} RidaHost;

/* How reflowable documents should be laid out. Fixed formats ignore it. */
typedef struct RidaLayout {
    uint32_t struct_size;
    float width;      /* width of a page, margins included */
    float height;     /* height of the reading area (for vh units) */
    float font_scale; /* 1.0 = the publisher's size */
    int dark;         /* the reader is using a dark theme */
    uint32_t fg, bg, link; /* 0xAARRGGBB */

    /* What the reader prefers over the publisher's choices. Zero or NULL means
     * no preference. Strings are only valid during the call: copy them. */
    const char *font_family;     /* for running text, not for code or symbols */
    const wchar_t *font_folder;  /* fonts installed inside the application */
    float line_height;           /* multiple of the font size */
    float margin;                /* at each side of the page, CSS px */
    int align;                   /* RidaAlign */
    float letter_spacing, word_spacing; /* em */
} RidaLayout;

typedef enum RidaAlign { RIDA_ALIGN_PUBLISHER, RIDA_ALIGN_LEFT, RIDA_ALIGN_JUSTIFY } RidaAlign;

enum {
    RIDA_PAGE_ESTIMATED = 1u << 0 /* size is a guess until prepare_page runs */
};

typedef struct RidaPageInfo {
    float width, height;
    uint32_t flags;
} RidaPageInfo;

/* A rectangle of a page. `x`,`y`,`w`,`h` are device pixels of the page once
 * multiplied by `scale`. The host fills `pixels` with the paper colour first. */
typedef struct RidaTile {
    float scale;
    int x, y, w, h;
    uint32_t *pixels;
    int stride;                /* in pixels */
    const volatile long *cancel; /* may be NULL; stop soon once non-zero */
} RidaTile;

/* A run of text: `utf8` occupies the rectangle x,y,w,h of the page. Runs come
 * in reading order; a run ending a line has `line_end` set. */
typedef struct RidaTextRun {
    const char *utf8;
    float x, y, w, h;
    int line_end;
} RidaTextRun;

typedef struct RidaLink {
    float x, y, w, h;
    int page;         /* target page, or -1 when `uri` is external */
    float target_y;
    const char *uri;  /* may be NULL */
} RidaLink;

typedef struct RidaOutlineItem {
    const char *title;
    int level; /* 0 = top */
    int page;  /* -1 if unknown */
    float y;
} RidaOutlineItem;

/* Callbacks return 0 to stop. Pointers are only valid during the call. */
typedef int (*RidaTextFn)(void *user, const RidaTextRun *run);
typedef int (*RidaLinkFn)(void *user, const RidaLink *link);
typedef int (*RidaOutlineFn)(void *user, const RidaOutlineItem *item);

enum {
    RIDA_FORMAT_REFLOW = 1u << 0 /* honours RidaLayout */
};

typedef struct RidaFormat {
    uint32_t abi;
    uint32_t struct_size;
    const char *id;      /* must equal the id in plugin.json */
    const char *version;
    uint32_t flags;

    /* Must return quickly whatever the file size: read an index, not content. */
    int (*open)(const RidaHost *host, const wchar_t *path, const char *password,
                const RidaLayout *layout, RidaDoc **out);
    void (*close)(RidaDoc *doc);

    int (*page_count)(RidaDoc *doc);
    int (*page_info)(RidaDoc *doc, int page, RidaPageInfo *out);
    /* Optional (may be NULL). Does the slow work for a page on a worker, after
     * which page_info for that page is exact. */
    int (*prepare_page)(RidaDoc *doc, int page);
    int (*render)(RidaDoc *doc, int page, const RidaTile *tile);

    /* All optional. */
    int (*outline)(RidaDoc *doc, RidaOutlineFn fn, void *user);
    int (*text)(RidaDoc *doc, int page, RidaTextFn fn, void *user);
    int (*links)(RidaDoc *doc, int page, RidaLinkFn fn, void *user);
    /* key: "title", "author", "series", "publisher", "date", "language",
     * "subject", "description". Writes a terminated string, returns its length,
     * 0 when the file does not say. */
    int (*metadata)(RidaDoc *doc, const char *key, char *buf, int size);
    int (*set_layout)(RidaDoc *doc, const RidaLayout *layout);
} RidaFormat;

/* Returns NULL when the plugin cannot work with `host_abi`. */
typedef const RidaFormat *(*RidaFormatEntry)(uint32_t host_abi);

#define RIDA_FORMAT_ENTRY_NAME "rida_format_entry"
#ifdef RIDA_PLUGIN_BUILD
__declspec(dllexport) const RidaFormat *rida_format_entry(uint32_t host_abi);
#endif

#ifdef __cplusplus
}
#endif
#endif
