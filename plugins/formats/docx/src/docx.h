/*
 * Word documents, translated to HTML for the shared engine.
 *
 * Every run of sections with the same paper becomes one flow: an HTML text laid
 * out as a strip cut into slices as tall as the text area. A page is one slice
 * (or several side by side, when the section has columns) plus its header,
 * footer and the objects anchored to the paper.
 */
#ifndef DOCX_H
#define DOCX_H

#include "kit/io.h"
#include "rida/format.h"
#include "web/web.h"

#define WIN32_LEAN_AND_MEAN
#define NOGDI /* its names clash with those of the style sheets */
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

#define MAX_DEPTH 60          /* tables in tables, text boxes in text boxes */
#define PX(twips) ((float)(twips) / 15.0f)

/* ---- tree.c: XML in memory, prefixes dropped ---- */

typedef struct Attr { const char *name, *value; } Attr;
typedef struct Node Node;
struct Node {
    const char *name;         /* NULL = text */
    const char *text;
    const Attr *attrs;
    int nattrs;
    Node *parent, *first, *last, *next;
};

Node *tree_parse(KArena *a, const char *s, size_t n);
const Node *kid(const Node *n, const char *name);         /* NULL-safe */
const Node *at(const Node *n, const char *path);          /* "pPr/sectPr" */
const Node *deep(const Node *n, const char *name);        /* first descendant */
const char *attr(const Node *n, const char *name);        /* NULL-safe */
const char *kid_val(const Node *n, const char *name);     /* attribute "val" of a child */
int is(const Node *n, const char *name);
int is_on(const char *val);                               /* of a present on/off property */
float num(const char *s, float fallback);
const Node *alternate(const Node *n);                     /* branch to read of mc:AlternateContent */

/* ---- the document ---- */

typedef struct Rel { const char *id, *target; int external; } Rel;
typedef struct Part { const char *path; Node *root; Rel *rels; int nrels, crels; } Part;

typedef struct StyleDef {
    const char *id, *name, *type;
    const Node *node;
    int base, next_hash;      /* indexes, -1 = none */
} StyleDef;

typedef struct Level {
    const Node *node;
    int start, format, restart, legal; /* format: a web list style, or -1 for "none" and bullets */
    const char *text;
} Level;
typedef struct Abstract { const char *id; Level lv[9]; int count[9]; u8 used[9]; } Abstract;
typedef struct Num { const char *id; int abstract; const Node *override[9]; u8 started[9]; } Num;

typedef struct Overlay {
    const char *anchor;       /* id of the paragraph that owns it */
    char *html;
    float x, y, w, h;         /* on the paper */
    int behind, page;
    WebDoc *doc;
} Overlay;

typedef struct Furniture { char *html; float height; int varies; WebDoc *doc; } Furniture; /* header or footer */
enum { HF_DEFAULT, HF_FIRST, HF_EVEN };

typedef struct Flow {
    const Node *sect;
    float w, h, top, bottom, left, right, head, foot, gap;
    int cols, title_page, restart, format; /* restart: first page number, -1 = goes on */
    int parity;               /* 1 odd, 2 even: where it must start */
    Furniture *hf[2][3];
    KBuf html;
    Overlay *overlays;
    int noverlays, coverlays;
    WebDoc *doc;
    int first, pages, number; /* first page, how many, number printed on the first */
    float text_h;
} Flow;

typedef struct Heading { const char *title, *anchor; int level, page; float y; } Heading;
typedef struct Mark { const char *id; int page; float y; } Mark;

typedef struct Side { int flow, which, kind, page; WebDoc *doc; int refs; u64 used; } Side; /* header of one page */

struct RidaDoc {
    RidaHost host;
    KZip *zip;
    KArena arena;             /* small parts read when opening */
    KArena work;              /* trees and strings of the translation */
    const char *main;
    int guess;                /* pages, before knowing */
    float guess_w, guess_h;
    const char *title, *author, *date, *language, *subject, *description;

    SRWLOCK lock;             /* laying out */
    volatile LONG ready;
    RidaLayout prefs;
    char *font_family;
    WebEnv *env;

    /* valid while translating */
    Part doc, styles_part, numbering, footnotes, endnotes, settings, theme, fonts;
    StyleDef *styles;
    int nstyles, cstyles, style_hash[256], default_p, default_t, default_c;
    const Node *def_rpr, *def_ppr;
    Abstract *abstracts;
    int nabstracts, cabstracts;
    Num *nums;
    int nnums, cnums;
    int compat, even_odd, sum_spacing, notes, enotes, ids;
    float tab_stop;
    KBuf css;                 /* rules of the classes made so far */
    struct ClassSlot { const char *css; int id; } *classes;
    int nclasses, cclasses;   /* the second is a power of two */
    KBuf enote_html;
    struct { const char *path; u8 key[16]; } font_keys[64];
    int nfont_keys;

    /* the result */
    Flow *flows;
    int nflows, cflows, pages;
    Heading *heads;
    int nheads, cheads;
    Mark *marks;
    int nmarks, cmarks;
    SRWLOCK side_lock;
    Side side[64];
    u64 clock;
};

/* ---- package.c ---- */
int docx_open_package(RidaDoc *d);
int part_load(RidaDoc *d, Part *p, const char *path);
int part_related(RidaDoc *d, const Part *from, const char *type, Part *out); /* by the end of the relationship type */
const Rel *part_rel(const Part *p, const char *id);
void part_free(Part *p);
u8 *docx_load(void *doc, const char *url, size_t *size);

/* ---- styles.c ---- */

/* Properties are looked up in the XML itself, from the strongest place to the
 * weakest: nothing has to be merged in advance. */
enum { LV_DEFAULTS, LV_TABLE, LV_PARA, LV_CHAR, LV_DIRECT };
typedef struct Layers { const Node *v[72]; u8 lv[72]; int n; } Layers;

void styles_read(RidaDoc *d);
int style_find(const RidaDoc *d, const char *id);
void layer_add(Layers *l, const Node *n, int lv);
void layer_style(const RidaDoc *d, Layers *l, int style, const char *part, int lv);
const Node *prop(const Layers *l, const char *name);
const char *prop_attr(const Layers *l, const char *name, const char *at, int *layer); /* attributes merge one by one */
int prop_on(const Layers *l, const char *name);
int prop_toggle(const Layers *l, const char *name);      /* styles that repeat it cancel out */
const char *theme_font(const RidaDoc *d, const char *slot);
int theme_color(const RidaDoc *d, const char *slot, u32 *rgb);
int hex_color(const char *s, u32 *rgb);
int word_color(const RidaDoc *d, const Node *n, const char *at, u32 *rgb); /* val/themeColor or fill/themeFill */
int shading(const RidaDoc *d, const Node *shd, u32 *rgb);
const char *border_css(const RidaDoc *d, const Node *b, char *buf, size_t n); /* "1pt solid #000", NULL = none */
int css_class(RidaDoc *d, const char *css);

/* ---- numbering.c ---- */
void numbering_read(RidaDoc *d);
const Level *numbering_level(RidaDoc *d, const char *num_id, int ilvl);
int numbering_level_of_style(RidaDoc *d, const char *num_id, const char *style);
void numbering_label(RidaDoc *d, const char *num_id, int ilvl, KBuf *out); /* counts one more */
int number_format(const char *name);
void number_text(KBuf *b, int v, int format);

/* ---- body.c ---- */
typedef struct Field { KBuf code; int result, skip; const char *href; } Field;

typedef struct Ctx {
    RidaDoc *d;
    const Part *part;
    KBuf *out;
    Flow *flow;
    Layers trpr, tppr;        /* what the table around gives */
    float width;              /* of the column, px */
    u32 ground;               /* colour behind the text */
    int furniture, note;      /* in a header; number of the note being written */
    int depth, break_page;
    Field fields[16];
    int nfields;
    /* the paragraph being written */
    const char *base_css, *open_tag, *anchor;
    int in_para, content, span, pending_break;
    float indent;
    const char *run_css, *run_href;
} Ctx;

void ctx_init(Ctx *c, RidaDoc *d, const Part *part, KBuf *out, Flow *flow, float width);
void ctx_free(Ctx *c);
void write_blocks(Ctx *c, const Node *parent, const Node *from, const Node *to); /* [from, to) */
void write_text(KBuf *b, const char *s);
void write_url(KBuf *b, const char *s);
void run_open(Ctx *c);        /* before writing inside a paragraph */
void write_table(Ctx *c, const Node *tbl);
void write_drawing(Ctx *c, const Node *drawing);
void write_vml(Ctx *c, const Node *pict);

/* ---- math.c ---- */
void write_math(Ctx *c, const Node *math);

/* ---- pages.c ---- */
void docx_ensure(RidaDoc *d);  /* translated and laid out */
void docx_forget(RidaDoc *d);
const Flow *docx_flow(const RidaDoc *d, int page);
WebDoc *docx_side(RidaDoc *d, int page, int which, float *y, int *slot);
void docx_side_release(RidaDoc *d, int slot, WebDoc *doc);

#endif
