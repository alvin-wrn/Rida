/* Executes content streams, painting on a canvas or collecting text. */
#ifndef PDF_INTERP_H
#define PDF_INTERP_H

#include "color.h"
#include "pdffont.h"

/* What fills or strokes are made with. */
typedef struct Ink {
    const ColorSpace *cs;
    u32 rgb;            /* the colour, when there is no pattern */
    const Obj *pattern; /* or NULL */
    float comps[MAX_COMPS];
} Ink;

typedef struct SoftMask { /* opacity of every pixel, kept in the alpha channel */
    int refs;
    KCanvas layer;
} SoftMask;

typedef struct GState {
    KMat ctm;
    Ink fill, stroke;
    float line_width, miter, dash_phase, dash[16];
    int ndash;
    KCap cap;
    KJoin join;
    float fill_alpha, stroke_alpha;
    KBlend blend;
    SoftMask *smask;
    const Font *font;
    float char_space, word_space, h_scale, leading, font_size, rise;
    int text_mode;
} GState;

typedef struct Saved {
    GState gs;
    KClipState clip;
} Saved;

typedef struct TextSink TextSink;

typedef struct Interp {
    Doc *d;
    KCanvas *canvas; /* page, or the transparency layer being drawn; NULL for text */
    TextSink *text;
    const volatile long *cancel;
    int stop;
    i64 ops_left;       /* limits that no honest page reaches */
    double pixels_left;
    GState gs;
    Saved *stack;
    int depth, cap;
    KMat base;          /* where pattern space sits: the page or the current form */
    const Obj *res;
    KPath path;
    KPt cur;
    int clip_rule;      /* pending W: 0 none, 1 non-zero, 2 even-odd */
    KMat tm, tlm;
    KPath text_clip;
    int nesting;        /* forms, patterns and Type 3 glyphs */
    int hidden;         /* depth of marked content switched off, or 0 */
    int marks;          /* open marked content sections */
    int fixed_color;    /* uncoloured pattern or glyph: colour operators are ignored */
    CacheItem **holds;  /* things in use until the end */
    int nholds, cholds;
    struct { KClipState base, clip; SoftMask *mask; } masked; /* last clip combined with a soft mask */
} Interp;

void interp_init(Interp *in, Doc *d, KCanvas *canvas, KMat ctm);
void interp_done(Interp *in);
void interp_run(Interp *in, const u8 *code, size_t n, const Obj *res);
/* Remembers a cache item until interp_done. */
void interp_hold(Interp *in, CacheItem *item);
void interp_save(Interp *in);
void interp_restore(Interp *in);
/* Counts work; returns 1 when it is time to give up. */
int interp_spend(Interp *in, double pixels);
int interp_nothing_visible(const Interp *in);

/* ---- paint.c ---- */

/* Between these two the clip also includes the soft mask. */
KClipState paint_begin(Interp *in);
void paint_end(Interp *in, KClipState s);
void paint_fill(Interp *in, const KPath *p, KMat m, int evenodd);
void paint_stroke(Interp *in, const KPath *p, KMat m);
/* Covers the clip with a pattern or a flat colour. */
void paint_ink(Interp *in, const Ink *ink, float alpha);
void paint_image(Interp *in, const Obj *stream);
void paint_clip(Interp *in, const KPath *p, KMat m, int evenodd);
void clip_release(KClipState s);
/* Whether the box, transformed, touches the clip. */
int paint_touches(const Interp *in, const float box[4], KMat m, float margin);
void ink_set_space(Interp *in, Ink *ink, const Obj *cs);
void ink_set_color(Ink *ink, const float *c, int n);

/* ---- form.c ---- */

void form_draw(Interp *in, const Obj *form);
void form_set_softmask(Interp *in, const Obj *dict);
void softmask_release(SoftMask *m);
void form_set_extgstate(Interp *in, const Obj *gs);
void annots_draw(Interp *in, const Page *p);
/* Whether the page has to be drawn on its own before it goes on the paper. */
int page_needs_group(Doc *d, const Page *p);

/* ---- showtext.c ---- */

void text_show(Interp *in, const Obj *string);
void text_adjust(Interp *in, double amount); /* a number inside TJ */
void text_begin(Interp *in);
void text_end(Interp *in);

/* ---- pattern.c, shading.c, mesh.c ---- */

void pattern_paint(Interp *in, const Ink *ink, float alpha);
void shading_paint(Interp *in, const Obj *shading, const Obj *res, KMat ctm, float alpha, int as_pattern);

typedef struct MeshVertex {
    float x, y;            /* device space */
    float c[MAX_COMPS];
} MeshVertex;
typedef struct ShadeColors { /* from the parameter or components to a colour */
    const ColorSpace *cs;
    Func *funcs[MAX_COMPS];
    int nfuncs;
    float t0, t1;
    u32 *lut; /* 256 colours over t0..t1 for one-parameter shadings */
} ShadeColors;
u32 shade_color(const ShadeColors *c, const float *v);
/* Draws a type 4 to 7 shading into px, which covers `area`, as opaque pixels. */
void mesh_draw(Interp *in, const Obj *shading, int type, KMat m, const ShadeColors *colors, u32 *px, KRect area);

/* ---- textout.c ---- */

/* `spacing` is the room left after the character on purpose. All in ems. */
TextSink *sink_new(RidaTextFn fn, void *user, float w, float h); /* size of the page */
void sink_char(TextSink *s, const char *utf8, int n, KMat m, float advance, float spacing, float ascent, float descent, int vertical);
void sink_free(TextSink *s); /* emits what is left */

#endif
