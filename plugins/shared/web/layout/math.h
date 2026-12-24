/* Equations: a tree of boxes with a baseline, made by mathtree.c, laid out by math.c. */
#ifndef WEB_MATH_H
#define WEB_MATH_H

#include "web/layout/box.h"

typedef enum {
    MATH_ROW, MATH_TOKEN, MATH_FRAC, MATH_ROOT, /* root: the second child is its index */
    MATH_SCRIPTS, /* base, then pairs of sub and superscript; those from `pre` on go in front */
    MATH_LIMITS,  /* base, under, over: an empty row where there is none */
    MATH_TABLE, MATH_TABLE_ROW, MATH_SPACE, MATH_ENCLOSE, MATH_PADDED
} MathKind;

enum { /* of an operator */
    MO_OPERATOR = 1, MO_STRETCHY = 2, MO_SYMMETRIC = 4, MO_LARGE = 8, MO_MOVABLE = 16, MO_ACCENT = 32, MO_FENCE = 64,
    MO_SIDEWAYS = 128, /* stretches along the line */
    MO_BREAK = 256     /* a line may end after it */
};
enum { MO_PREFIX, MO_INFIX, MO_POSTFIX };

/* What the box itself draws, from its left side and its baseline. */
typedef struct MathPiece {
    u8 kind, flip;     /* PIECE_*; flip: a root that opens to the left */
    u16 face;
    u32 glyph;
    float x, y, w, h;  /* origin of a glyph and its size each way; else a rectangle or a line from corner to corner */
    float line;        /* thickness */
} MathPiece;
enum { PIECE_GLYPH, PIECE_BAR, PIECE_LINE, PIECE_ELLIPSE };

typedef struct MathBox {
    u8 kind, display, level, accent;
    u8 done, under_accent, stretched; /* stretched: the pieces replace the letters */
    int pre;           /* scripts: how many come after the base */
    u32 cp;            /* an operator of one character */
    int op, form;
    float lspace, rspace, min_size, max_size; /* pixels */
    float asc, desc, italic;
    float lean;        /* of the glyph: where its accent goes, from the middle */
    float rule;        /* fraction: thickness of the bar in pixels, < 0 = so many times that of the font */
    u8 align[2];       /* TA_* of a numerator and denominator, or of the columns */
    const char *columns, *lines, *row_lines, *notation;
    const char *size[5]; /* width, height, depth, lspace, voffset as written */
    int span, rows, col; /* of a cell */
    MathPiece *v;
    int n, cap;
} MathBox;

/* Letters of the same size look the same: a style is large, and an equation has many boxes. */
typedef struct MathLook {
    const Style *from;
    int level, orient, look; /* LOOK_* or a mathvariant */
    Style *style, *inside;   /* of the box, and of the text in it */
} MathLook;

typedef struct MathBuild {
    WebDoc *d;
    MathLook *looks;   /* MATH_LOOKS of them, empty at first */
    int orient;
    void *user;
    void (*fill)(void *user, Box *block, WebNode *n); /* what a token holds */
} MathBuild;

#define MATH_LOOKS 256

/* The boxes for a <math>, cut where lines may end. Returns how many. */
int web_math_tree(const MathBuild *b, WebNode *math, Box **out, int cap);
Box *web_math_core(Box *b); /* the operator that a box amounts to, or NULL: x with scripts is still x */

/* mathops.c */
int web_math_operator(u32 cp, int form, float *before, float *after); /* MO_* */
u32 web_math_letter(u32 cp, int variant);
int web_math_variant(const char *name);
float web_math_length(const char *v, float em, float otherwise); /* "2em", "3px", "thinmathspace", 1.5 = em */

#endif
