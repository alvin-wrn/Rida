/* Renaming and moving documents. Never overwrites and never deletes. */
#ifndef APP_FILEOPS_H
#define APP_FILEOPS_H

#include "library/books.h"

/* `name` without extension, which is kept. Tells the reader how it went. */
void book_rename(Book *b, const char *name);
void book_move(Book *b, const wchar_t *folder);
/* Those waiting for a folder to be chosen. */
void moving_set(Book *const *v, int n);
Book *moving_first(void);
void moving_go(const wchar_t *folder);
/* 0 if Windows would not accept it as a file name. */
int file_name_valid(const char *name);

#endif
