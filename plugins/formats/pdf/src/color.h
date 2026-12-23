/* Functions and colour spaces. */
#ifndef PDF_COLOR_H
#define PDF_COLOR_H

#include "doc.h"

#define MAX_COMPS 32

typedef struct Func Func;
/* Lives in the arena. NULL if damaged. */
Func *func_load(Doc *d, KArena *a, const Obj *o);
int func_inputs(const Func *f);
int func_outputs(const Func *f);
/* `out` has room for MAX_COMPS values. */
void func_eval(const Func *f, const float *in, float *out);

typedef enum { CS_GRAY, CS_RGB, CS_CMYK, CS_LAB, CS_INDEXED, CS_TINT, CS_PATTERN } CsKind;
typedef struct ColorSpace ColorSpace;
struct ColorSpace {
    CsKind kind;
    int n;                  /* components; 0 for a plain Pattern */
    const ColorSpace *base; /* Indexed, tint alternate, uncoloured patterns */
    const Func *tint;
    int none;               /* Separation /None paints nothing */
    const u8 *table;        /* Indexed: base->n bytes per entry */
    int entries;
    float white[3], range[4]; /* Lab */
};

const ColorSpace *cs_device(int comps); /* 1, 3 or 4 */
const ColorSpace *cs_pattern(void);
/* A colour space by name or definition; `res` resolves names. Never NULL.
 * *item may receive a cache hold to be released when done with it. */
const ColorSpace *cs_get(Doc *d, const Obj *res, const Obj *o, CacheItem **item);
/* Uncached, for definitions living in temporary memory. */
const ColorSpace *cs_load(Doc *d, KArena *a, const Obj *res, const Obj *o);
void cs_default_color(const ColorSpace *cs, float *c);
/* The natural range of component i, which is the default Decode of images. */
void cs_range(const ColorSpace *cs, int i, int bpc, float r[2]);
u32 cs_rgb(const ColorSpace *cs, const float *c); /* 0xFFRRGGBB */
u32 cmyk_rgb(u32 c, u32 m, u32 y, u32 k);         /* 0..255, 255 = full ink */

#endif
