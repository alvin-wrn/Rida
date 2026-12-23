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
#define SHELF_TRASH 900
#define SHELF_COLLECTION 1000 /* and its id: a collection is one more section */

typedef enum { SORT_TITLE, SORT_AUTHOR, SORT_RECENT, SORT_ADDED, SORT_SIZE, SORTS } ShelfSort;
int shelf_sortable(int s); /* the others have an order of their own */
int sort_ascending(ShelfSort sort, int reversed);

/* Recomputed only when something changed. Valid until the next call. */
/* type: name of a format, as format_label gives it; "" = all of them */
int shelf_list(int s, ShelfSort sort, int reversed, const char *query, const char *type, const LibItem *const **v);
int shelf_count(int s);
int book_on_shelf(const Book *b, int s, u64 now);
typedef struct ShelfType { char name[64]; int count; } ShelfType;
int shelf_types(int s, ShelfType *v, int max); /* the kinds of document there are in it */

/* For a document that may not be in the library folders. */
const LibItem *shelf_item(Book *b);

/* Ignores case and accents. */
int text_contains(const char *s, const char *what);

#endif
