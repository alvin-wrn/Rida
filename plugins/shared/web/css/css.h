/* Style sheets: tokens, rules, selectors, media queries and the cascade. */
#ifndef WEB_CSS_H
#define WEB_CSS_H

#include "web/css/style.h"
#include "web/dom/dom.h"
#include "web/web.h"

/* ---- tokens (token.c) ---- */

typedef enum {
    T_EOF, T_IDENT, T_FUNC, T_AT, T_HASH, T_STRING, T_URL, T_NUMBER, T_PERCENT, T_DIM, T_DELIM, T_COLON, T_SEMI, T_COMMA,
    T_LBRACK, T_RBRACK, T_LPAREN, T_RPAREN, T_LBRACE, T_RBRACE
} CssTokType;

typedef enum {
    U_NONE, U_PX, U_PT, U_PC, U_IN, U_CM, U_MM, U_Q, U_EM, U_REM, U_EX, U_CH, U_IC, U_LH, U_RLH, U_VW, U_VH, U_VMIN, U_VMAX,
    U_DEG, U_RAD, U_GRAD, U_TURN, U_DPI, U_DPCM, U_DPPX, U_FR, U_S, U_MS, U_CQW, U_CQH, U_CQMIN, U_CQMAX, U_REX, U_CAP, U_UNKNOWN
} CssUnit;

typedef struct CssTok {
    u8 type;
    u8 ws;     /* white space before it */
    u8 unit;   /* dimensions */
    char ch;   /* delimiters */
    float num;
    const char *s; /* name, string, address or unit */
} CssTok;

/* Tokens end with a T_EOF that is not counted. Relative addresses are resolved
 * against `base` here, so that a value can be used far from its sheet. */
CssTok *css_tokenize(KArena *a, const char *text, size_t n, const char *base, int *count);
int css_is(const CssTok *t, const char *ident); /* identifier, ignoring case */
int css_func(const CssTok *t, const char *name);
/* Index just past the block or function opening at i (i + 1 for others). */
int css_skip(const CssTok *t, int n, int i);
/* Index of the next top-level comma or n. */
int css_comma(const CssTok *t, int n, int i);

/* ---- declarations ---- */

typedef struct CssDecl {
    u16 prop;           /* property, shorthand or CSS_CUSTOM */
    u8 important, has_var;
    int n;
    const CssTok *v;
    const char *name;   /* custom properties */
} CssDecl;

typedef struct CssBlock {
    CssDecl *v;
    int n;
} CssBlock;

#define CSS_CUSTOM 0xFFFF
#define CSS_ALL 0xFFFE
#define CSS_SHORTHAND 0x4000 /* shorthand ids start here */
#define CSS_LOGICAL 0x2000   /* with the id of a side: as written left to right, turned by the text's direction */

/* ---- selectors (selector.c) ---- */

typedef struct CssSelector CssSelector;
typedef struct CssSelList {
    CssSelector *v;
    int n;
} CssSelList;

typedef enum {
    PSEUDO_NONE, PSEUDO_BEFORE, PSEUDO_AFTER, PSEUDO_FIRST_LINE, PSEUDO_FIRST_LETTER, PSEUDO_MARKER, PSEUDO_COUNT,
    PSEUDO_IGNORED = PSEUDO_COUNT
} CssPseudo;

typedef struct CssSimple {
    u8 kind, op, icase, spare;
    u32 hash;
    const char *name, *value;
    CssSelList list;
    int a, b; /* an+b */
} CssSimple;

typedef struct CssCompound CssCompound;
struct CssCompound {
    CssSimple *v;
    int n;
    char comb;         /* how `left` relates to this one: ' ' '>' '+' '~' */
    CssCompound *left;
};

struct CssSelector {
    CssCompound *right;
    u32 spec;          /* ids << 20 | classes << 10 | types */
    u8 pseudo;
    u32 key;           /* hash of an id, class or type the subject must have, 0 = any */
};

/* How a list of selectors is read. */
typedef struct CssSelMode {
    int forgiving;            /* drops bad ones instead of failing */
    int relative;             /* REL_* */
    const CssSelList *parent; /* what & stands for; NULL = the scope */
    int depth;
} CssSelMode;
enum { REL_NONE, REL_NESTED /* inside a rule: "& " is understood */, REL_SCOPE /* may start with a combinator */, REL_HAS };

int css_parse_selectors(KArena *a, const CssTok *t, int n, const CssSelMode *m, CssSelList *out);

typedef struct CssFind {
    const WebNode *scope;     /* :scope; NULL = the root */
    const WebNode *anchor;    /* what :has() is about */
    int budget;
    int *walk;                /* nodes :has() may still visit in this document */
} CssFind;
int css_match(const CssSelector *s, const WebNode *n, CssFind *f);
int css_match_list(const CssSelList *l, const WebNode *n, CssFind *f);

/* ---- sheets (parse.c) ---- */

typedef struct CssMedia CssMedia;
struct CssMedia {
    const CssTok *t;
    int n;
    const CssMedia *outer;
};

#define CSS_MAX_LAYERS 256
typedef struct CssLayer CssLayer;
struct CssLayer {
    const char *name;         /* NULL = anonymous */
    const CssLayer *outer;
    const CssMedia *media;
    int id;                   /* index in the sheet */
};

typedef struct CssScope CssScope;
struct CssScope {
    CssSelList root, limit;   /* root.n = 0: the whole document */
    const CssScope *outer;
};

/* The at-rules around a rule. */
typedef struct CssWhere {
    const CssMedia *media, *container;
    const CssLayer *layer;
    const CssScope *scope;
} CssWhere;

typedef struct CssRule {
    const CssSelector *sel;
    const CssBlock *block;
    const CssWhere *at;
} CssRule;

typedef struct CssImport {
    const char *url;
    const CssMedia *media;
    const CssLayer *layer;
    int nlayers;              /* layers named before it */
} CssImport;

/* @counter-style, or symbols() */
typedef struct CssSymbol { const char *s; int weight; } CssSymbol;
typedef struct CssCounterStyle {
    const char *name;
    u8 system;                /* CS_* */
    int first;                /* fixed: value of the first symbol */
    CssSymbol *symbols;
    int nsymbols;
    const char *negative[2], *prefix, *suffix, *pad, *fallback, *extends;
    int pad_n;
    struct { int lo, hi; } range[4];
    int nranges;
} CssCounterStyle;
enum { CS_SYMBOLIC, CS_CYCLIC, CS_NUMERIC, CS_ALPHABETIC, CS_ADDITIVE, CS_FIXED, CS_EXTENDS };
typedef struct CssCounterStyles { const CssCounterStyle **v; int n, cap; } CssCounterStyles;
/* counter.c: the body of an @counter-style; symbols(...). 0 = not valid. */
int css_counter_style(KArena *a, const char *name, const CssTok *t, int n, CssCounterStyle *out);
int css_symbols(KArena *a, const CssTok *t, int n, CssCounterStyle *out);

typedef struct CssUnicodeRange { u32 lo, hi; } CssUnicodeRange;
typedef struct CssFontSrc { const char *name; int local; } CssFontSrc;
typedef struct CssFontFace {
    const char *family;
    int weight_lo, weight_hi, italic;
    CssFontSrc *src;
    int nsrc;
    CssUnicodeRange *ranges;
    int nranges;
} CssFontFace;

typedef struct CssSheet {
    KArena arena;
    CssRule *rules;
    int nrules, crules;
    CssImport *imports;
    int nimports, cimports;
    CssFontFace *faces;
    int nfaces, cfaces;
    const CssLayer **layers;  /* in order of appearance */
    int nlayers, clayers;
    CssCounterStyle *counters;
    int ncounters, ccounters;
} CssSheet;

CssSheet *css_sheet_parse(const char *text, size_t n, const char *base);
void css_sheet_free(CssSheet *s);
/* Body of a style="" attribute. */
CssBlock *css_block_parse(KArena *a, const char *text, size_t n, const char *base);

/* ---- media queries (media.c) ---- */

int css_media_match(const CssMedia *m, const WebView *v);
/* @container: n is the element being styled; its ancestors have their style. */
int css_container_match(const CssMedia *m, const WebNode *n, const WebView *v);
/* Size of the nearest container of n, or NULL. */
const float *css_container_of(const WebNode *n, const char *name, int both_axes);
int css_supports(const CssTok *t, int n);

/* ---- properties (props.c, shorthand.c, value.c) ---- */

/* Everything a value may depend on while it is being computed. */
typedef struct CssCtx {
    KArena *arena;
    const Style *parent;
    Style *style;       /* under construction; font size and colour come first */
    const WebView *view;
    float root_size;    /* font size of <html> */
    int author;         /* the declaration comes from the book, not from our defaults */
    int font_size_prop; /* em means the parent's size */
    int depth;
    const float *container; /* width and height for cqw and friends; NULL = the page */
    int used_container;
} CssCtx;

typedef int (*CssParser)(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out);

typedef struct CssProp {
    const char *name;
    u16 offset, size;  /* inside Style; the inherited ones are in its first part */
    CssParser parse;
    const void *arg;
    const char *initial;
} CssProp;

extern const CssProp css_props[];
extern const int css_prop_count;
int css_prop_find(const char *name); /* property or shorthand id; -1. Drops vendor prefixes. */
int css_prop_inherited(int id);
const Style *css_initial_style(void);
/* 1 if the value is acceptable for the property. */
int css_valid(int prop, const CssTok *t, int n);
int css_prop_turn(int id, int rtl, int writing_mode); /* a logical side as a physical one */

/* Splits a shorthand into longhands; returns how many, 0 if invalid. */
#define CSS_MAX_LONGHANDS 24
int css_expand(int shorthand, KArena *a, const CssTok *t, int n, CssDecl *out);
int css_shorthand_find(const char *name);
/* Lists the longhands a shorthand resets. */
int css_shorthand_props(int shorthand, u16 out[CSS_MAX_LONGHANDS]);

/* Value readers used by more than one file. All return the tokens used, 0 = no. */
enum {
    LEN_PCT = 1, LEN_AUTO = 2, LEN_NONE = 4, LEN_NORMAL = 8, LEN_SIZE = 16, /* min-content and friends */
    LEN_NUMBER = 32, /* a bare number is pixels (SVG) */
    LEN_POSITIVE = 64
};
int css_length(CssCtx *cx, const CssTok *t, int n, int flags, CssLen *out);
int css_number(CssCtx *cx, const CssTok *t, int n, float *out); /* also calc() */
int css_angle(const CssTok *t, float *degrees);
int css_angle_calc(CssCtx *cx, const CssTok *t, int n, float *degrees); /* also calc() */
int css_list_type(const char *name); /* LS_*, or -1 */
int css_color(CssCtx *cx, const CssTok *t, int n, CssColor *out);
int css_image(CssCtx *cx, const CssTok *t, int n, CssImage *out);
int css_position(CssCtx *cx, const CssTok *t, int n, CssLen out[2]);
/* effect.c: whole values, in the form of property parsers */
int css_shape(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out);
int css_filter(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out);
int css_border_sides(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out);
int css_is_image(const CssTok *t);
int css_keyword(const CssTok *t, const char *const *names); /* index or -1 */

u32 css_named_color(const char *name, int *ok);
u32 css_dark_adapt(u32 argb, const WebView *v);

/* ---- cascade (cascade.c) ---- */

typedef struct CssCascade CssCascade;
CssCascade *css_cascade_new(KArena *a, const WebView *v);
/* Layers of a sheet up to `until`, so that they come before those of an import.
 * `outer` is the layer the sheet is in (0 = none); returns the one of `last`. */
int css_cascade_layers(CssCascade *c, const CssSheet *s, int until, int outer, const CssLayer *last);
/* Sheets must outlive the cascade. Origins: 0 = ours, 1 = author. */
void css_cascade_add(CssCascade *c, const CssSheet *s, int origin, int outer);
/* Computes n->style and n->pseudo for a whole tree. Returns 1 if the result
 * depends on the size of a container, known only after layout. */
int css_cascade_run(CssCascade *c, WebNode *root, const char *base_url);
void css_cascade_free(CssCascade *c);
u8 css_blockify(u8 display);
/* Style of an anonymous box: inherited values from `parent`, the rest initial. */
Style *css_anonymous_style(KArena *a, const Style *parent, u8 display);

#endif
