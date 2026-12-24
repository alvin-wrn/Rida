/*
 * Formulas written in LaTeX, only the mathematics of it. The source is read into
 * a tree (kit/tex.h), and the tree is laid out with the distances of the
 * mathematical font of Windows (layout.c). It never fails, but
 * what it could not be sure of is told in `doubt`.
 *
 * Nothing in here draws: a formula is a list of glyphs and bars around a baseline.
 */
#ifndef APP_FORMULA_H
#define APP_FORMULA_H

#include "kit/font.h"
#include "kit/tex.h"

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
    TexDoubt doubt;    /* if it is broken, show its source instead */
} Formula;

/* `size` in pixels; `display`: on a line of its own, with larger sums and fractions. */
Formula *formula_make(const char *tex, size_t n, float size, int display);
void formula_free(Formula *f);
/* The same, remembered. Good until the next frame. UI thread only. */
const Formula *formula_get(const char *tex, size_t n, float size, int display);

#endif
