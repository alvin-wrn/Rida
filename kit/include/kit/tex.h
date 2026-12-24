/*
 * Formulas written in LaTeX, only the mathematics of it, read into a tree. The
 * program draws it (app/src/formula) and the Markdown plugin writes it as MathML.
 */
#ifndef KIT_TEX_H
#define KIT_TEX_H

#include "kit/base.h"

typedef enum { C_ORD, C_OP, C_BIN, C_REL, C_OPEN, C_CLOSE, C_PUNCT, C_INNER } TexClass; /* sets the space around */
typedef enum { ST_DISPLAY, ST_TEXT, ST_SCRIPT, ST_TINY } TexStyle;

typedef enum {
    N_ROW,      /* first */
    N_GLYPH,    /* cp; cp2 where the font does not have it */
    N_WORDS,    /* text; cp: 1 bold, 2 italic */
    N_FRAC,     /* a over b; bare: without the bar */
    N_ROOT,     /* a, index b or NULL */
    N_SCRIPTS,  /* a with b below and c above; either may be NULL */
    N_ACCENT,   /* cp over a (or under it), as wide as it if `wide` */
    N_ARROW,    /* cp as wide as c above it and b below */
    N_FENCE,    /* cp and cp2 around; first: parts, each with the bar before it in cp */
    N_DELIM,    /* cp as tall as `size` */
    N_TABLE,    /* first: rows of cells */
    N_SPACE,    /* size */
    N_STYLE,    /* a in the style `style` */
    N_BOXED, N_STRUCK, N_PHANTOM /* a; phantom: size 1 = only its width, 2 = only its height */
} TexKind;

typedef struct TexNode TexNode;
struct TexNode {
    u8 kind, cls;
    u8 large;   /* grows in ST_DISPLAY */
    u8 limits;  /* its scripts go above and below: 1 = in ST_DISPLAY, 2 = always */
    u8 bare, wide, under;
    signed char style; /* -1: that of where it is */
    u32 cp, cp2;
    float size; /* em */
    const char *text;
    TexNode *a, *b, *c;
    TexNode *first, *last, *next;
    /* tables */
    char align[24];   /* l c r of each column; the last ones repeat */
    u32 bars;         /* bit i: a line before column i */
    u8 paired;        /* columns go two by two: only half of the gaps */
    u8 tight, rule;   /* rule: of a row, a line above it */
};

/* What a name stands for. NULL if it is not a symbol. */
typedef struct TexSymbol { const char *name; u16 cp; u8 cls, large; } TexSymbol;
const TexSymbol *k_tex_symbol(const char *name);
TexClass k_tex_class(u32 cp, int *large); /* of a character written as it is */

/* What keeps a formula from being trusted. A sign that is missing changes what it
 * says, so nothing is left out without saying it here. */
typedef struct TexDoubt {
    int broken;    /* it is not complete, or not LaTeX, or too large: the tree is a guess. Show the source */
    int unknown;   /* commands that are not known: they are in the tree as they were written */
    char what[40]; /* the first thing that was not understood: "\foo" */
} TexDoubt;

/* Reads all of it. Never NULL. */
TexNode *k_tex_read(KArena *a, const char *s, size_t n, TexDoubt *doubt);

/* A formula inside a text: $..$, $$..$$, \(..\), \[..\] or \begin{x}..\end{x} at s.
 * Returns where it ends, NULL if there is none; `a` and `b` are its limits. A sum
 * of money is not one. */
const char *k_tex_find(const char *s, const char *end, const char **a, const char **b, int *display);

#endif
