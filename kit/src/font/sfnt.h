/* Table directory of a TrueType / OpenType font. Internal to the font readers. */
#ifndef KIT_SFNT_H
#define KIT_SFNT_H

#include "kit/font.h"

typedef struct KTable {
    const u8 *p;
    size_t n;
} KTable;

typedef struct KSfnt {
    int units, long_loca, nhm;
    KTable cmap, glyf, loca, hmtx, kern, gpos, gsub, gdef, post, cff, math;
    const u8 *best_cmap; /* chosen Unicode subtable */
    size_t best_len;
    int symbol;
    int *pair_lookups;   /* GPOS subtable offsets for 'kern' */
    int npairs, cpairs;
    int *liga_lookups, *vert_lookups; /* GSUB subtable offsets */
    int nligas, cligas, nverts, cverts;
} KSfnt;

KFont *k_sfnt_open(KFont *f, int index);
void k_sfnt_free(KFont *f);
int k_sfnt_cmap_lookup(const u8 *t, size_t n, u32 cp);
int k_glyf_outline(const KFont *f, int glyph, KPath *out);
void k_gpos_init(KSfnt *s);
void k_gsub_init(KSfnt *s);
int k_gpos_kern(const KSfnt *s, int left, int right); /* font units */
u8 *k_woff_unpack(const u8 *d, size_t n, size_t *size);
extern u8 *(*k_woff2_unpack)(const u8 *d, size_t n, size_t *size); /* NULL until k_font_use_woff2 */

/* Bounds-checked big-endian reads: out of range reads as 0. */
static inline int k_t16(KTable t, size_t o) { return o + 2 <= t.n ? k_be16(t.p + o) : 0; }
static inline int k_ts16(KTable t, size_t o) { return (int16_t)k_t16(t, o); }
static inline u32 k_t32(KTable t, size_t o) { return o + 4 <= t.n ? k_be32(t.p + o) : 0; }

#endif
