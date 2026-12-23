/*
 * Deleting documents, in the way the reader has chosen.
 *
 * Rīdā's own trash only hides them: the file stays where it is until the trash
 * is emptied. What was marked, written or read is kept in any case, and comes
 * back if the same file does.
 */
#ifndef APP_BIN_H
#define APP_BIN_H

#include "library/books.h"

typedef enum { DELETE_TRASH, DELETE_WINDOWS, DELETE_FOREVER, DELETE_WAYS } DeleteWay;

DeleteWay delete_way(void);
void delete_way_set(DeleteWay w);
int trash_days(void); /* after which they are deleted for good, 0 = never */
void trash_days_set(int days);

/* It asks first whenever it could not be undone. */
void books_delete(Book *const *v, int n);
void books_restore(Book *const *v, int n);
void books_erase(Book *const *v, int n); /* for good, from the trash */
void trash_empty(void);
int trash_count(void);
void trash_step(void); /* every frame: those whose time has come */

#endif
