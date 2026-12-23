/* Internal interfaces of the JPEG 2000 decoder (ITU-T T.800). */
#ifndef CODECS_JPX_H
#define CODECS_JPX_H

#include "kit/base.h"
#include "mq.h"

#define JPX_MAX_COMPS 32
#define JPX_MAX_LEVELS 32

enum { /* code-block styles */
    STYLE_BYPASS = 1, STYLE_RESET = 2, STYLE_TERMINATE = 4, STYLE_CAUSAL = 8, STYLE_SEGMENTATION = 32
};

typedef struct JpxComp { /* from SIZ */
    int depth, is_signed, dx, dy;
    int x0, y0, w, h; /* on its own grid */
    u16 *plane;       /* unsigned, depth reduced to 16 bits at most */
} JpxComp;

typedef struct JpxCoding { /* COD, COC, QCD, QCC and RGN of a component */
    int own_coding, own_quant; /* set by a component-specific marker */
    int levels, xcb, ycb, style, reversible;
    u8 precinct[JPX_MAX_LEVELS + 1]; /* log2 sizes: x in the low nibble, y in the high one */
    int quant_style, guard;
    u16 step[3 * JPX_MAX_LEVELS + 1];
    int nsteps, roi_shift;
} JpxCoding;

typedef struct JpxProgression {
    int res0, res1, comp0, comp1, layers, order;
} JpxProgression;

typedef struct JpxParams {
    int order, layers, mct;
    JpxProgression poc[64];
    int npoc;
    JpxCoding c[JPX_MAX_COMPS];
} JpxParams;

typedef struct JpxTile {
    int seen, own_poc;
    JpxParams *par; /* NULL = those of the main header */
    KBuf data;      /* packets of all its tile-parts */
    KBuf headers;   /* packet headers, when stored apart (PPM, PPT) */
    int separate;
} JpxTile;

typedef struct Jpx {
    int x0, y0, x1, y1;   /* image on the reference grid */
    int tx0, ty0, tw, th; /* tile grid */
    int across, down, ncomp;
    JpxComp comp[JPX_MAX_COMPS];
    JpxParams par;
    JpxTile *tile;
} Jpx;

/* jpx_tile.c. Decodes a tile into the planes of the components. */
void jpx_tile_decode(Jpx *j, int index);

/* jpx_block.c. Entropy decoding of one code-block. */
typedef struct JpxSegment { /* passes that share a coder run */
    int passes, max_passes;
    size_t len;
} JpxSegment;
enum { BAND_LL, BAND_HL, BAND_LH, BAND_HH };
typedef struct JpxBlockCoder JpxBlockCoder;
JpxBlockCoder *jpx_block_new(void);
void jpx_block_free(JpxBlockCoder *b);
/* Returns w x h signed values in units of half a quantisation step: the lowest
 * bit holds the middle of the remaining uncertainty. NULL on nonsense. */
const i32 *jpx_block_decode(JpxBlockCoder *b, const u8 *d, size_t n, const JpxSegment *seg, int nseg, int w, int h,
                            int planes, int band, int style);

/* jpx_wavelet.c. One synthesis step in place: `a` holds the four bands of a
 * w x h region as quadrants, low frequencies first; x0, y0 is its origin. */
int jpx_wavelet_53(i32 *a, size_t stride, int x0, int y0, int w, int h);
int jpx_wavelet_97(float *a, size_t stride, int x0, int y0, int w, int h);

#endif
