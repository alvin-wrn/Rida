/*
 * Documents that are one loose text file: HTML, and what can be turned into it.
 * A plugin says how to convert; opening, layout, contents and links are here.
 */
#ifndef FLOW_H
#define FLOW_H

#include "kit/io.h"
#include "rida/format.h"

/* What a converter may ask while it works. */
typedef struct FlowInput {
    const char *text;   /* UTF-8, terminated */
    size_t size;
    KArena *arena;      /* lives as long as the document */
    /* What the file says of itself; NULL = look for it in the HTML. */
    const char *title, *author, *date, *language;
    void *ctx;
    /* A file near the document, by a relative path. k_free it. NULL if it is not there. */
    u8 *(*load)(void *ctx, const char *ref, size_t *size);
} FlowInput;

typedef struct FlowKind {
    const char *css;    /* default rules, weaker than those of the document */
    int plain;          /* 1: the text never has a design of its own */
    void (*convert)(FlowInput *in, KBuf *html); /* NULL: it is HTML already */
} FlowKind;

/* The table of functions of a plugin of this family. */
#define FLOW_FORMAT(id, version)                                                                       \
    {RIDA_FORMAT_ABI, sizeof(RidaFormat), id, version, RIDA_FORMAT_REFLOW, flow_open, flow_close,      \
     flow_page_count, flow_page_info, flow_prepare, flow_render, flow_outline, flow_text, flow_links,  \
     flow_metadata, flow_set_layout}

extern const FlowKind flow_kind; /* defined by the plugin */

int flow_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out);
void flow_close(RidaDoc *d);
int flow_page_count(RidaDoc *d);
int flow_page_info(RidaDoc *d, int page, RidaPageInfo *out);
int flow_prepare(RidaDoc *d, int page);
int flow_render(RidaDoc *d, int page, const RidaTile *t);
int flow_outline(RidaDoc *d, RidaOutlineFn fn, void *user);
int flow_text(RidaDoc *d, int page, RidaTextFn fn, void *user);
int flow_links(RidaDoc *d, int page, RidaLinkFn fn, void *user);
int flow_metadata(RidaDoc *d, const char *key, char *buf, int size);
int flow_set_layout(RidaDoc *d, const RidaLayout *l);

/* source.c: gives an id to every heading that has none, so that the contents can
 * lead to it. Appends to `out`. */
void flow_number_headings(const char *html, size_t n, KBuf *out);
/* Text as HTML: escapes & < > ". */
void flow_escape(KBuf *b, const char *s, size_t n);

#endif
