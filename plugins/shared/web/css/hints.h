#ifndef WEB_HINTS_H
#define WEB_HINTS_H

#include "web/dom/dom.h"

/* Appends the declarations an element's old-style attributes stand for. */
void web_hints(const WebNode *n, KBuf *css);

/* Default rules, and the ones every reflowable book starts from (ua.c). */
extern const char web_ua_css[], web_ua_math_css[];

#endif
