/* What the pieces of the file browser share. */
#ifndef APP_BROWSER_STATE_H
#define APP_BROWSER_STATE_H

#include "library/library.h"
#include "views/views.h"

typedef enum { ENTRY_FILE, ENTRY_FOLDER, ENTRY_PLACE, ENTRY_DRIVE } EntryKind;

typedef struct Entry {
    EntryKind kind;
    char *name;
    char *where; /* found by searching: the folder it is in, seen from here */
    wchar_t *path;
    u64 size, modified;
    double used; /* drives: how full, 0..1 */
} Entry;

typedef struct Listing {
    wchar_t *dir; /* NULL = drives and known folders */
    char query[96];
    int serial, failed, full;
    BrowseMode mode;
    Entry *v;
    int n, cap;
} Listing;

typedef enum { ORDER_NAME, ORDER_DATE, ORDER_SIZE } EntryOrder;

/* browser_list.c: reads a folder, or looks for `query` in it and below, on a
 * worker. browser_listed is called with the result unless a newer one was asked. */
void listing_ask(const wchar_t *dir, const char *query, BrowseMode mode);
void listing_free(Listing *l);
void listing_sort(Listing *l, EntryOrder order, int reversed);
void browser_listed(Listing *l);

/* browser_peek.c: what there is in a folder, before letting the library in. */
void peek_draw(R r, const wchar_t *path, const Entry *file);
void peek_stop(void);

const char *entry_icon(EntryKind k);
void size_text(u64 bytes, char *out, size_t size);

#endif
