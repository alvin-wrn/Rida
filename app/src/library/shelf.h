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

/* SORT_OWN: the order of the section itself; it cannot be reversed. */
typedef enum { SORT_OWN = -1, SORT_TITLE, SORT_AUTHOR, SORT_RECENT, SORT_ADDED, SORT_SIZE, SORT_TYPE, SORT_PROGRESS, SORT_PAGES, SORT_TIME, SORT_SERIES, SORTS } ShelfSort;
int shelf_has_order(int s); /* it has an order of its own */
int sort_ascending(ShelfSort sort, int reversed);

typedef enum { STATE_ANY, STATE_UNREAD, STATE_READING, STATE_FINISHED } ShelfState;
/* What is left out of a section. All zeros: nothing. */
typedef struct ShelfFilter {
    char query[128], type[64], tag[64]; /* type: name of a format, as format_label gives it */
    int in;    /* id of a collection, IN_NONE = those in no collection */
    int state; /* a ShelfState */
    int favorite;
} ShelfFilter;
#define IN_NONE -1

/* Recomputed only when something changed. Valid until the next call. f may be NULL. */
int shelf_list(int s, ShelfSort sort, int reversed, const ShelfFilter *f, const LibItem *const **v);
int shelf_count(int s);
int shelf_count_with(int s, const ShelfFilter *f); /* looks at all of them: not for every frame */
int book_on_shelf(const Book *b, int s, u64 now);
typedef struct ShelfName { char name[64]; } ShelfName;
int shelf_types(int s, ShelfName *v, int max); /* the kinds of document there are in it */
int shelf_tags(int s, ShelfName *v, int max);  /* and the tags, by name */
int shelf_tagged(void); /* there is some tag somewhere */

/* Pages of paper; 0 if unknown or if the format has none of its own. */
int item_pages(const LibItem *it);
float book_done(const Book *b); /* 0..1 */
/* For a document that may not be in the library folders. */
const LibItem *shelf_item(Book *b);

/* Ignores case and accents. */
int text_contains(const char *s, const char *what);
/* Which name goes first, as the explorer of Windows does: 2 before 10, and the
 * alphabet of the reader. */
int text_order(const char *a, const char *b);

#endif
