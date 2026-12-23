/* The reading view. UI thread only. */
#ifndef APP_READER_H
#define APP_READER_H

#include "ui/ui.h"

#include <wchar.h>

void reader_open(const wchar_t *path);
void reader_close(void);
void reader_draw(R r);
void reader_theme_changed(void);
void reader_formats_changed(void); /* a document that no format could open, may now */ /* reflowable books follow the theme */
void reader_path_changed(const wchar_t *from, const wchar_t *to); /* renamed by us */
void reader_left(void);          /* another view is shown */
void reader_check_file(void);    /* something changed on disk */

int reader_quiet(void);          /* only the page is wanted on screen */
u32 reader_ground(void);         /* colour around the page */
int reader_active(void);         /* a document is open or opening */
const char *reader_title(void);  /* "" if none */
const wchar_t *reader_path(void);
int reader_page(void);
int reader_page_count(void);
void reader_go(int page, float y);
void reader_show_panel(const char *key); /* sidebar tab of an extension */
char *reader_selection(void);            /* k_free */
char *reader_page_text(int page);        /* k_free */

#endif
