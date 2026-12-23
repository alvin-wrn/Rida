/* Draws the views of extensions with the app's own widgets. */
#ifndef APP_EXT_UI_H
#define APP_EXT_UI_H

#include "rida/extension.h"
#include "ui/ui.h"

/* Runs a build function from r's top-left corner; returns the height used. r.h
 * is what can be seen, and `ground` the colour of the groups. */
float ext_ui_run(u32 seed, R r, u32 ground, void (*build)(void *, const RidaUi *), void *user);

#endif
