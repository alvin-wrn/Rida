/*
 * HTML + CSS engine shared by the reflowable formats.
 *
 * A WebEnv belongs to one book: it loads resources and caches what chapters
 * have in common (style sheets, fonts, images). A WebDoc is one document laid
 * out for one view; opening it does all the slow work, after which it never
 * changes and can be painted and queried from any thread.
 */
#ifndef WEB_H
#define WEB_H

#include "kit/draw.h"
#include "kit/font.h"

typedef struct WebEnv WebEnv;
typedef struct WebDoc WebDoc;

typedef struct WebLoader {
    void *ctx;
    /* Returns the bytes of a resource (release with k_free), terminated past its
     * size, or NULL. `url` is absolute inside the book. Any thread may call it. */
    u8 *(*load)(void *ctx, const char *url, size_t *size);
} WebLoader;

typedef struct WebView {
    float width, height;   /* viewport, CSS pixels */
    float font_scale;      /* applies to every font size, absolute ones too */
    int dark;              /* adapt the author's colours to a dark page */
    u32 fg, bg, link;      /* 0xAARRGGBB; used when the author says nothing */
    float margin_x, margin_y; /* around the document */
    float column_em;       /* widest text column, 0 = no limit */
    float page_height;     /* > 0: paged media, content is cut in slices this tall */
    int fixed;             /* fixed-layout page: no margins, height = viewport */
    const char *user_css;  /* extra default rules, weaker than the author's */
    /* What the reader prefers over the author's choices; 0 = nothing. */
    const char *font_family; /* running text; not code, mathematics or symbols */
    float line_height;       /* multiple of the font size */
    int align;               /* 1 left, 2 justify: paragraphs that are not centred */
    float letter_spacing, word_spacing; /* em */
} WebView;

WebEnv *web_env_new(const WebLoader *loader, size_t image_budget);
void web_env_free(WebEnv *env); /* after every document that uses it */

/* Parses, styles and lays out. Never fails: damaged input gives what it can. */
WebDoc *web_doc_open(WebEnv *env, const char *url, const u8 *data, size_t n, const WebView *view);
void web_doc_free(WebDoc *doc);

void web_doc_size(const WebDoc *doc, float *w, float *h);
size_t web_doc_memory(const WebDoc *doc);
int web_doc_page_count(const WebDoc *doc); /* paged media */

/* Paints the part inside the canvas' clip; `m` maps CSS pixels to device ones. */
void web_doc_paint(const WebDoc *doc, KCanvas *c, KMat m, const volatile long *cancel);

/* Text in reading order, a word or so at a time. Callbacks return 0 to stop. */
typedef int (*WebTextFn)(void *user, const char *utf8, float x, float y, float w, float h, int line_end);
int web_doc_text(const WebDoc *doc, WebTextFn fn, void *user);
/* `href` is absolute inside the book, fragment included, or an external URL. */
typedef int (*WebLinkFn)(void *user, const char *href, float x, float y, float w, float h);
int web_doc_links(const WebDoc *doc, WebLinkFn fn, void *user);
/* The same for what lies between two heights: cheap in a long strip. */
int web_doc_text_in(const WebDoc *doc, float y0, float y1, WebTextFn fn, void *user);
int web_doc_links_in(const WebDoc *doc, float y0, float y1, WebLinkFn fn, void *user);
/* Vertical position of an element by id. */
int web_doc_anchor(const WebDoc *doc, const char *id, float *y);
/* Visits elements having an id, in document order. */
typedef void (*WebAnchorFn)(void *user, const char *id, float y);
void web_doc_anchors(const WebDoc *doc, WebAnchorFn fn, void *user);

/* ---- addresses (url.c) ---- */

/* Resolves a reference against a book path: "a/b.html" + "../c%20d.png#x" gives
 * "c d.png#x". References with a scheme are returned as they are. k_free it. */
char *web_url_resolve(const char *base, const char *ref);
int web_url_external(const char *url); /* has a scheme such as https: or mailto: */

/* Decodes a document to UTF-8 following its BOM or declaration. NULL if it
 * already is; otherwise release with k_free. */
char *web_to_utf8(const u8 *data, size_t n, size_t *out_n);

#endif
