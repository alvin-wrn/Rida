/* What the files of the library view share. */
#ifndef APP_LIBRARY_PARTS_H
#define APP_LIBRARY_PARTS_H

#include "library/shelf.h"
#include "ui/ui.h"

typedef struct LibraryView {
    int section; /* a Shelf, SHELVES for the statistics, SHELF_TRASH, or SHELF_COLLECTION + id; -1 = not read yet */
    char type[64], query[128];
    UiScroll scroll;
    const LibItem *const *v; /* what is listed in this frame */
    int count;
    int cursor, anchor; /* for the keyboard, and for Shift: indices, -1 */
    int first, last;    /* what is on the screen: [first, last) */
    const Book *pointed; /* the one under the mouse, or that was */
    float shown_h;
    int by_keys;        /* the cursor is shown only to those who use it */
} LibraryView;
extern LibraryView lib;

void library_go(int section);
void library_relist(void); /* v and count, for the present section and filters */
const char *library_section_name(int s);

/* library_side.c */
void library_side_draw(R r);

/* library_menu.c */
Book *const *library_picked(int *n); /* of those listed */
void library_pick_none(void);
/* For the one under the pointer or, if it is among the chosen ones, for all. */
void library_menu(Book *b, float x, float y);
void library_collect(Book *b, float x, float y); /* which collections it is in */
void library_empty_menu(void); /* where there is no document */
void library_collection_menu(int id);
void library_trash_menu(void);
void library_new_collection(void);
void library_types_menu(float x, float y);
R library_bar_place(R r, int n);
void library_bar_draw(R r); /* what can be done with the chosen ones */
void library_delete_key(void);
void library_rename_key(void);

#endif
