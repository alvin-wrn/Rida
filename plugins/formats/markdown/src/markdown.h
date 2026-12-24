/* Markdown as CommonMark describes it, with what GitHub adds: tables, tasks,
 * strikethrough, bare addresses, footnotes, formulas and headings one can link to. */
#ifndef MARKDOWN_H
#define MARKDOWN_H

#include "flow/flow.h"

typedef struct Line { const char *s; int n; } Line; /* indentation without tabs */

typedef struct Ref {
    struct Ref *next;
    const char *label, *url, *title;
} Ref;

typedef struct Note {
    struct Note *next;
    const char *label;
    Line *lines;
    int n, number, uses;
} Note;

typedef struct Slug {
    struct Slug *next;
    const char *s;
    int n;
} Slug;

typedef struct Md {
    KArena *a;
    Ref *refs[256];
    Note *notes, *order[1024]; /* in the order they are mentioned */
    int norder;
    Slug *slugs[256];
    int budget;                /* of nested things, for hostile files */
    const char *unknown[12];   /* what was not understood in the formulas */
    int nunknown, doubts;
} Md;

void md_convert(FlowInput *in, KBuf *html);

/* inline.c */
void md_inline(Md *m, KBuf *o, const char *s, int n);
/* As links look for it: without case and with single spaces. In the arena. */
const char *md_label(Md *m, const char *s, int n);
Note *md_note(Md *m, const char *label);
/* A destination or a title at `i`; returns the index past it, -1 if there is none. */
int md_destination(Md *m, const char *s, int n, int i, const char **out);
int md_title(Md *m, const char *s, int n, int i, const char **out);
/* The length of the tag, comment or declaration at s, 0 if it is not one. */
int md_tag(const char *s, int n);

/* math.c */
/* A formula at `i`: returns the index past it, 0 if there is none. */
int md_find_math(const char *s, int n, int i, const char **a, const char **b, int *display);
void md_math(Md *m, KBuf *o, const char *tex, size_t n, int display);
void md_doubts(const Md *m, KBuf *o); /* at the end: what the marks beside formulas mean */

#endif
