#ifndef WEB_COUNTERS_H
#define WEB_COUNTERS_H

#include "web/css/css.h"

/* Appends the number in a list style, without its suffix. */
void web_counter_text(KBuf *b, int value, int list_style);
/* What a list marker shows, suffix included. */
void web_marker_text(KBuf *b, int value, const CssListType *type);

#endif
