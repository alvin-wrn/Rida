/* Our own title bar: logo, navigation, title and window buttons. */
#ifndef APP_TITLEBAR_H
#define APP_TITLEBAR_H

#include "ui/ui.h"

#define TITLEBAR_HEIGHT 44.0f

typedef enum { TITLEBAR_CLIENT, TITLEBAR_DRAG, TITLEBAR_MAXIMIZE } TitlebarHit;

/* Draws the bar and cuts it from *r. Returns the free rectangle between the
 * logo and the window buttons, for navigation. Returns 1 in *logo if clicked. */
R titlebar(R *r, int *logo);
/* Widgets inside the bar must be declared, so they are not a drag area. */
void titlebar_widget(R r);
TitlebarHit titlebar_hit(float x, float y);

#endif
