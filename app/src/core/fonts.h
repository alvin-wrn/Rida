/* The font families there are to read with. UI thread only. */
#ifndef APP_FONTS_H
#define APP_FONTS_H

#include <wchar.h>

typedef struct FontFamily { char *name; int added; } FontFamily; /* added: installed in Rīdā */

/* Sorted, those added first. Looks for them in the background the first time:
 * 0 until then. */
int fonts_list(const FontFamily **v);
typedef enum { FONT_FOR_BOOKS, FONT_FOR_UI } FontUse;
void fonts_start(void); /* the one of the interface, before there is a window */
void font_install_for(FontUse use); /* what the next one is wanted for */
/* Copies a .ttf or .otf into Rīdā's own folder, not into Windows. */
void font_install(const wchar_t *file);

#endif
