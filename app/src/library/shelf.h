/* Sections of the library: which documents belong to each, and in what order. */
#ifndef APP_SHELF_H
#define APP_SHELF_H

#include "library/library.h"

typedef enum {
    SHELF_ALL,
    SHELF_READING,   /* started and not finished */
    SHELF_FAVORITES,
    SHELF_MOST_READ, /* by time */
    SHELF_NEW,       /* added in the last 30 days */
    SHELF_UNREAD,    /* never opened */
    SHELF_FORGOTTEN, /* started, and not opened for 30 days */
    SHELF_FINISHED,
    SHELVES
} Shelf;

typedef enum { SORT_TITLE, SORT_AUTHOR, SORT_RECENT, SORT_ADDED, SORT_SIZE, SORTS } ShelfSort;
int shelf_sortable(Shelf s); /* the others have an order of their own */
int sort_ascending(ShelfSort sort, int reversed);

/* Recomputed only when something changed. Valid until the next call. */
int shelf_list(Shelf s, ShelfSort sort, int reversed, const char *query, const LibItem *const **v);
int shelf_count(Shelf s);
int book_on_shelf(const Book *b, Shelf s, u64 now);

/* For a document that may not be in the library folders. */
const LibItem *shelf_item(Book *b);

/* Ignores case and accents. */
int text_contains(const char *s, const char *what);

#endif
