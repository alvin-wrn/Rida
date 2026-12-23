/*
 * Formulas written in LaTeX, only the mathematics of it. The source is read into
 * a tree (tex.c, with the names of symbols.c), and the tree is laid out with the
 * distances of the mathematical font of Windows (layout.c). It never fails: what
 * is not known is shown by its name, and what is left open is closed.
 *
 * Nothing in here draws: a formula is a list of glyphs and bars around a baseline.
 */
#ifndef APP_FORMULA_H
#define APP_FORMULA_H

#include "kit/font.h"

typedef struct FormulaMark {
    const KFont *font; /* NULL: a bar */
    int glyph;
    float x, y;        /* origin of the glyph, or corner of the bar; y grows downwards from the baseline */
    float size, w, h;  /* of the glyph; of the bar */
} FormulaMark;

typedef struct Formula {
    float w, asc, desc;
    FormulaMark *v;
    int n, cap;
    int unknown;       /* commands shown by their name */
} Formula;

/* `size` in pixels; `display`: on a line of its own, with larger sums and fractions. */
Formula *formula_make(const char *tex, size_t n, float size, int display);
void formula_free(Formula *f);
/* The same, remembered. Good until the next frame. UI thread only. */
const Formula *formula_get(const char *tex, size_t n, float size, int display);

/* A formula inside a text: $..$, $$..$$, \(..\), \[..\] or \begin{x}..\end{x} at s.
 * Returns where it ends, NULL if there is none; `a` and `b` are its limits. A sum
 * of money is not one. */
const char *formula_find(const char *s, const char *end, const char **a, const char **b, int *display);

#endif
