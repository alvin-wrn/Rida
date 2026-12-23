/*
 * The box tree and its layout. Built once per document by build.c, sized and
 * placed by the files next to it, and read-only afterwards.
 *
 * Coordinates: a box's x, y are the corner of its border box relative to the
 * corner of its parent's border box. Inline boxes have no geometry of their
 * own (x = y = 0); what they paint is described by the fragments of the block
 * that contains their lines.
 */
#ifndef WEB_BOX_H
#define WEB_BOX_H

#include "web/css/css.h"
#include "web/env.h"

typedef struct Box Box;
#define WEB_NOTE_GAP 10    /* over the footnotes of a page */
#define WEB_MAX_NESTING 400 /* boxes inside boxes: more than the parser lets through */

typedef enum {
    BOX_BLOCK,    /* block container: blocks or lines inside */
    BOX_INLINE, BOX_TEXT, BOX_BR, BOX_WBR, BOX_TAB,
    BOX_TABLE, BOX_ROW_GROUP, BOX_ROW, BOX_CELL,
    BOX_FLEX, BOX_GRID, BOX_REPLACED,
    BOX_RUBY,     /* one base with its annotation: children are two blocks */
    BOX_TURN,     /* its only child is written in another direction: see turn.c */
    BOX_MATH      /* part of an equation: see math.h */
} BoxType;

/* An element of a line: one glyph, or a mark for something else. */
typedef enum {
    ATOM_GLYPH, ATOM_OPEN, ATOM_CLOSE, ATOM_OBJECT, ATOM_FLOAT, ATOM_ABS, ATOM_BREAK, ATOM_TAB, ATOM_SHY,
    ATOM_BIDI /* a control character, in `glyph` */
} AtomType;
enum {
    AF_BREAK = 1,      /* a line may start here */
    AF_SPACE = 2,      /* stretches when justifying; hangs at the end of a line */
    AF_CJK = 4,        /* room may be added after it when justifying */
    AF_WORD = 8,       /* breaking before it is only allowed when nothing else fits */
    AF_RTL = 16,
    AF_UPRIGHT = 32,   /* stands upright in vertical text */
    AF_KEEP = 64,      /* a space that is not removed at line ends */
    AF_MARK = 128      /* carries an emphasis mark */
};
#define GLYPH_SMALL 0x80000000u /* in Atom.glyph: drawn at SMALL_CAPS of the size */
#define SMALL_CAPS 0.8f
#define GLYPH_ID(g) ((g) & 0xFFFF)
#define GLYPH_MOVE(g) ((g) >> 16 & 0x7FFF) /* index in Inline.moves, 0 = stays */
typedef struct Atom {
    Box *box;          /* text, inline or object box */
    u32 text;          /* offset in Inline.text */
    u32 glyph;
    float adv;
    u16 face;
    u8 type, flags;
} Atom;

typedef struct Move { float x, y; int back; } Move; /* from the pen, y up */

typedef enum { FRAG_TEXT, FRAG_BOX, FRAG_OBJECT, FRAG_LEADER } FragType;
typedef struct Frag {
    Box *box;
    float x, y, w, h;  /* relative to the block; text: y is the baseline */
    int a0, a1;        /* atoms */
    float space_add, cjk_add;
    u8 type, rtl;
    u8 first, last;    /* pieces of an inline box: has its left / right edge */
    u8 alt;            /* atoms come from Inline.first_atoms */
    char leader;
} Frag;

typedef struct Line {
    float x, y, w, h, baseline; /* relative to the block's border box */
    int f0, f1;
} Line;

typedef struct Inline {
    struct Inline *next; /* list of the document, to free them */
    char *text;
    u32 len;
    Atom *atoms, *first_atoms; /* first_atoms: shaped with ::first-line */
    int natoms, nfirst;
    Move *moves, *first_moves;
    Line *lines;
    int nlines, clines;
    Frag *frags;
    int nfrags, cfrags;
    u8 *levels;        /* bidirectional level per atom, when rtl */
    u8 rtl;            /* has right-to-left text */
    u8 base_rtl;       /* direction of the paragraph, when rtl */
    u8 marks;          /* has emphasis marks */
    u8 effects;        /* inline boxes to paint apart */
} Inline;

typedef struct Replaced {
    u8 kind;           /* REPL_* */
    const char *url;
    float w, h;        /* natural size, 0 = unknown */
    float ratio;       /* w / h, 0 = none */
    float cap;         /* tallest it may be drawn, whatever the author says; 0 = no limit */
    u8 centred;        /* filled the line before the limit shrank it: the room left goes to both sides */
    const WebNode *svg;
} Replaced;
enum { REPL_IMAGE, REPL_SVG, REPL_PLACEHOLDER };

typedef struct Edge { float w; u8 style; CssColor color; const Style *from; } Edge;
typedef struct Cell {
    int row, col, rowspan, colspan;
    Edge edge[4];      /* collapsed borders */
    float base;        /* baseline from the top of the cell */
    float content_h;
} Cell;

typedef struct Column { const Style *style; int span; } Column;
typedef struct Table {
    int rows, cols;
    float *col_x, *col_w;
    Column *columns;
    int ncolumns;
    Box *captions;     /* first caption; linked by next */
    Box **cells;
    int ncells, ccells;
    float grid_x, grid_y, grid_w, grid_h; /* the part with rows, without captions */
    Box **row_box;     /* in visual order */
    int *grid;         /* index in cells + 1, rows x cols; NULL if too big */
    float edge[4];     /* collapsed borders: half of the widest at each side */
    float header_h;    /* rows repeated at the top of each page */
    int header_rows;
    float *heads;      /* where the header is painted again */
    int nheads, cheads;
} Table;

/* Columns: the content is one tall strip cut in slices shown side by side, in
 * as many rows as pages they cross. */
typedef struct Rows {
    float first, mid, last; /* heights */
    int n, per;        /* rows, and slices in each; n = 0: as many as needed */
} Rows;
typedef struct Slices {
    int n;
    float w, gap;      /* of a slice */
    float x, y;        /* first slice, relative to the border box */
    float next;        /* from the first row to the second */
    Rows rows;
    int rtl;
    float mirror;      /* height of a box whose top and bottom were exchanged, else 0 */
} Slices;

typedef struct Strut { float pos, neg; } Strut; /* margins being collapsed */

struct Box {
    u8 type;
    u8 anon;           /* has no element of its own */
    u8 lines;          /* children are inline level and laid out in lines */
    u8 has_content;    /* lines that are not just white space */
    u8 atomic;         /* inline level from outside (inline-block, image...) */
    u8 abs, flt;       /* out of flow */
    u8 bfc;            /* starts a block formatting context */
    u8 positioned, stacking;
    u8 cont, split;    /* inline box continued from / in another line container */
    u8 through;        /* margins collapse through it (set by layout) */
    u8 marker;
    u8 note;           /* footnote body: goes to the foot of the page */
    u8 tcy;            /* horizontal in vertical: kept upright */
    u8 intrinsic_ok, center_blocks;
    u8 forced;         /* must start a new page */
    u8 settled;        /* laid out with the conditions in `asked` */
    u8 flip;           /* ruby: annotated on the other side */
    u8 turn;           /* BOX_TURN: quarters of a turn, clockwise */
    Style *style;
    const Style *first_line;
    WebNode *node;     /* element, or the parent element for text */
    const WebNode *link;
    Box *parent, *first, *last, *next, *prev;
    float x, y, w, h;
    float margin[4], pad[4], border[4]; /* top right bottom left, used values */
    float static_x, static_y;
    float ink[4];      /* everything it paints, relative to x, y: x0 y0 x1 y1 */
    Strut below;       /* bottom margin, with those of its last children */
    float push;        /* how far its first line had to move to the next page */
    float min_w, max_w; /* intrinsic widths of the border box */
    float asked[5];    /* containing width and height, forced width and height, shrink */
    const char *text;
    u32 text_len;
    Inline *inl;
    Replaced *repl;
    Table *table;
    Cell *cell;
    Slices *slices;
    struct Outline *outline; /* of a float with a shape */
    struct SubGrid *sub; /* tracks lent by the grid it is in */
    struct MathBox *math;
    Box *marker_box;   /* list marker outside the text */
    Box *abs_list, *abs_next; /* out-of-flow boxes that this one contains */
    Box **layers;      /* stacking context: positioned descendants by z-index */
    int nlayers, clayers;
};

typedef struct Face {
    KFont *font;
    u8 bold, oblique, embedded; /* synthesised styles */
    const CssUnicodeRange *ranges;
    int nranges;
    u32 asked;         /* last feature looked for, and whether it is there */
    u8 answer, contextual;
} Face;

typedef struct Anchor { const char *id; float y; } Anchor;
typedef struct Note { Box *box; const Box *owner; int line, page; float y; } Note;

struct WebDoc {
    WebEnv *env;
    KArena arena;
    WebView view;
    char *url;
    WebNode *root;
    Box *root_box;
    const Style *canvas_style; /* background painted over the whole page */
    const Box *canvas_box;
    Inline *inlines;
    Face **faces;
    int nfaces, cfaces;
    const CssFontFace **font_rules;
    int nfont_rules, cfont_rules;
    CssCounterStyles counter_styles;
    struct FontList *font_lists;
    struct Shaping *shapers;
    Box **inline_abs;  /* out-of-flow boxes contained by an inline box */
    int ninline_abs, cinline_abs;
    Note *notes;       /* footnotes of paged media */
    int nnotes, cnotes;
    float *reserve;    /* room taken by them, per page */
    int nreserve, creserve;
    float width, height;
    int pages;         /* slices of the content strip; 0 = not cut */
    float page_h;      /* height of each */
    const WebNode *svg; /* the document is just this drawing */
    Box **foreign;     /* HTML inside drawings */
    int nforeign, cforeign;
    int vertical;      /* OR_* of the page */
    int text_size, pictures; /* to tell picture pages apart */
    CssSheet **own_sheets; /* from <style> */
    int nown_sheets, cown_sheets;
    Anchor *anchors;
    int nanchors, canchors;
    int is_image;      /* an SVG file used as a picture: loads no other SVG */
    size_t memory;
};

/* ---- building (build.c) ---- */

void web_build_boxes(WebDoc *d);
void web_build_foreign(WebDoc *d);  /* only the HTML inside drawings */

/* ---- fonts (text/fonts.c) ---- */

int web_face_for(WebDoc *d, const Style *s, const char *lang, u32 cp, int prefer); /* index in faces */
int web_face_primary(WebDoc *d, const Style *s);
/* Same as web_face_for for characters already seen, changing nothing; -1 = none. */
int web_face_find(const WebDoc *d, const Style *s, u32 cp);
/* Metrics of the primary font in pixels; the sum is a "normal" line height. */
void web_font_extent(WebDoc *d, const Style *s, float *ascent, float *descent, float *gap);
float web_line_height(WebDoc *d, const Style *s);

/* ---- layout ---- */

/* shape-outside: pairs of points, from the corner of the margin box. */
typedef struct Outline { float w, h, margin; KPt *v; int n; } Outline;

typedef struct FloatRect { float x0, y0, x1, y1; const Outline *shape; } FloatRect;
typedef struct Bfc {
    FloatRect *v[2];   /* left, right */
    int n[2], cap[2];
    float fy;          /* position of its origin in the paged strip, < 0 = not paged */
} Bfc;

typedef struct Layout {
    WebDoc *d;
    float page_h;      /* height of a slice, 0 = continuous */
    const Rows *rows;  /* they have different heights: page_h is the tallest */
    int depth;
    int notes_ok;
    int budget;        /* boxes laid out so far, to stop runaway documents */
    int columns;       /* multi-column blocks around this one */
} Layout;

typedef struct Place {
    Bfc *bfc;          /* the context the box is in; NULL if it starts one */
    float bx, by;      /* where its border box is in that context */
    float fy;          /* in the paged strip, when bfc is NULL; < 0 = not paged */
    float cb_h;        /* containing block height, < 0 = indefinite */
    float force_w, force_h; /* border box sizes decided by the parent, < 0 = none */
    u8 shrink;         /* automatic width fits the content */
} Place;
Place web_place(void);  /* nothing forced, not paged */

void web_layout_doc(WebDoc *d);
void web_layout_foreign(WebDoc *d);
/* Sizes a box and lays out what is inside. cb_w: containing block width. */
void web_layout_box(Layout *L, Box *b, float cb_w, const Place *p);
void web_resolve_edges(Box *b, float cb_w);       /* margins, borders, padding */
void web_intrinsic(Layout *L, Box *b);            /* fills min_w, max_w */
float web_inner_x(const Box *b);                  /* left border + padding */
float web_inner_y(const Box *b);
float web_edges(const Box *b, int axis);          /* borders and padding of both sides */
void web_shift_content(Box *b, float dy);
KMat web_box_transform(const Box *b);            /* around its own corner (paint.c) */
float web_box_baseline(const Box *b, int last);   /* from the top, < 0 = none */
float web_avoid_break(Layout *L, float fy, float h); /* shift needed to not straddle pages */
float web_page_left(Layout *L, float fy);
int web_page_of(const Layout *L, float fy);
float web_page_start(const Layout *L, int page);
void web_layout_abs(Layout *L, Box *cb);
void web_relative_offset(const Box *b, float cb_w, float cb_h, float *dx, float *dy);
/* Used size along one axis, honouring min and max; -1 for automatic. */
float web_definite(const Box *b, CssLen l, float basis, int axis);
float web_clamp_size(const Box *b, float border_size, float cb_w, float cb_h, int axis);
float web_replaced_size(const Box *b, float cb_w, float cb_h, float *h);

/* Each returns the height of the content. x, y offsets come from the box. */
float web_layout_flow(Layout *L, Box *b, float w, float cb_h, Bfc *bfc, float bx, float by);
float web_layout_lines(Layout *L, Box *b, float w, Bfc *bfc, float bx, float by);
float web_layout_columns(Layout *L, Box *b, float w, float cb_h, float fy);
float web_layout_table(Layout *L, Box *b, float cb_w, const Place *p, float fy); /* border box height; sets b->w */
float web_layout_flex(Layout *L, Box *b, float w, float h, float fy);
float web_layout_grid(Layout *L, Box *b, float w, float h, float fy);
int web_slice_at(const Slices *s, float y);       /* which slice a height of the strip falls in */
typedef struct Slice { float x, y, from, h; } Slice; /* corner in the border box; top in the strip; height */
Slice web_slice(const Slices *s, int k);
void web_layout_ruby(Layout *L, Box *b);
void web_layout_math(Layout *L, Box *b);
void web_place_notes(Layout *L);                  /* footnotes, once every line has its page */

/* Intrinsic widths of the content alone. */
void web_lines_intrinsic(Layout *L, Box *b, float *min, float *max);
void web_table_intrinsic(Layout *L, Box *b, float *min, float *max);
void web_flex_intrinsic(Layout *L, Box *b, float *min, float *max);
void web_grid_intrinsic(Layout *L, Box *b, float *min, float *max);

/* ---- floats (float.c) ---- */

void web_float_edges(const Bfc *f, float y, float h, float *x0, float *x1);
float web_float_next(const Bfc *f, float y);      /* next y where the room changes, or y */
float web_float_clear(const Bfc *f, int clear);   /* bottom of the floats, -1e9 if none */
void web_float_add(Bfc *f, int side, FloatRect r);
/* shape.c */
const Outline *web_float_outline(WebDoc *d, Box *b); /* NULL = just its box */
int web_outline_edge(const Outline *o, float y0, float y1, int left, float *x);
float web_float_bottom(const Bfc *f);
void web_bfc_free(Bfc *f);
void web_place_float(Layout *L, Box *c, float cb_w, Bfc *bfc, float left, float y); /* left, y: content origin, in bfc */

/* ---- text (text/shape.c) ---- */

void web_shape(WebDoc *d, Box *b); /* builds b->inl from the inline children */
void web_free_shapers(WebDoc *d);

/* ---- writing modes (turn.c) ---- */

int web_orient(int writing_mode);                 /* OR_* */
int web_turn_between(int outer, int inner);
void web_turn_styles(WebDoc *d);
Style *web_oriented(KArena *a, const Style *s, int orient); /* a copy */
Style *web_outer_style(KArena *a, const Style *s, int orient, Style *inner);
KMat web_upright_mat(int orient, float w, float h);
void web_upright_sides(int orient, const float in[4], float out[4]);
KMat web_turn_mat(const Box *b);
KMat web_strip_mat(const WebDoc *d, int k, float *from);
int web_strip_at(const WebDoc *d, float y, float h);
void web_layout_turn(Layout *L, Box *b, float cb_w, const Place *p);
void web_exchange_ends(WebDoc *d);                       /* after layout: left-to-right lines */

/* ---- strut ---- */

static inline void web_strut_add(Strut *s, float m) {
    if (m > s->pos) s->pos = m;
    if (m < s->neg) s->neg = m;
}
static inline void web_strut_join(Strut *s, Strut t) {
    web_strut_add(s, t.pos);
    web_strut_add(s, t.neg);
}
static inline float web_strut(Strut s) { return s.pos + s.neg; }

static inline int web_in_flow(const Box *b) { return !b->abs && !b->flt && !b->note; }

#endif
