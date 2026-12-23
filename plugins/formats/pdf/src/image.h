/* Image XObjects and inline images, ready to draw. */
#ifndef PDF_IMAGE_H
#define PDF_IMAGE_H

#include "color.h"

typedef struct Image {
    KImage *im;
    int stencil; /* only the alpha matters: it is painted with the fill colour */
} Image;

/* Size in samples of the finest of the picture and its masks. 0 if damaged. */
int image_size(Doc *d, const Obj *stream, int *w, int *h);
/* The image shrunk 2^level times, which is much cheaper to hold than the
 * original when a high resolution scan is shown small. NULL if unusable.
 * A finer version already in the cache may be returned instead. */
const Image *image_get(Doc *d, const Obj *res, const Obj *stream, int level, CacheItem **item);
/* Uncached, for inline images. Free with image_free. */
Image *image_load(Doc *d, const Obj *res, const Obj *stream, int level);
void image_free(void *image);

#endif
