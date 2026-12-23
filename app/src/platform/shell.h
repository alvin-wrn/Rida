/* Small exchanges with Windows: clipboard and links. */
#ifndef APP_SHELL_H
#define APP_SHELL_H

#include <wchar.h>

void clipboard_set(const char *utf8);
char *clipboard_get(void); /* with \n as line end; empty if there is no text. k_free */
/* Opens http, https and mailto links in the default program; others are refused:
 * a document must not be able to start programs. */
int open_external(const char *uri);
void show_in_folder(const wchar_t *file); /* selected in the Explorer */

#endif
