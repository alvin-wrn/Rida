/* Resources shared by the documents of one book. Safe from any thread. */
#ifndef WEB_ENV_H
#define WEB_ENV_H

#include "web/css/css.h"

typedef struct WebImage {
    KImage *raster;
    WebDoc *svg;
    float w, h;
} WebImage;

u8 *web_env_load(WebEnv *e, const char *url, size_t *size); /* data: too; k_free it */
const CssSheet *web_env_sheet(WebEnv *e, const char *url);  /* NULL if missing */
const CssSheet *web_env_default_sheet(WebEnv *e, const char *css); /* one per distinct text */
KFont *web_env_font(WebEnv *e, const char *url);
/* Natural size without decoding. 0 if it is missing or not a picture. */
int web_env_image_size(WebEnv *e, const char *url, float *w, float *h);
const WebImage *web_env_image(WebEnv *e, const char *url);  /* NULL if unusable */
void web_env_image_release(WebEnv *e, const WebImage *im);

#endif
