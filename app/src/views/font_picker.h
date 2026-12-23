/* Choosing a font family: for the documents, and for the interface. */
#ifndef APP_FONT_PICKER_H
#define APP_FONT_PICKER_H

#include "core/fonts.h"
#include "ui/ui.h"

typedef struct FontPicker {
    int open;
    char filter[60];
    UiScroll scroll;
} FontPicker;

/* value: "" = the usual one, called `usual`. Returns the new y. */
float font_picker(R r, float y, FontPicker *p, FontUse use, char *value, size_t size, const char *usual, int *changed);

#endif
