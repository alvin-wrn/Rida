/* What the files of the library view share. */
#ifndef APP_LIBRARY_PARTS_H
#define APP_LIBRARY_PARTS_H

#include "library/shelf.h"
#include "ui/ui.h"

typedef struct LibraryView {
    int section; /* a Shelf, SHELVES for the statistics, SHELF_TRASH, or SHELF_COLLECTION + id; -1 = not read yet */
    ShelfFilter filter; /* as chosen; library_filter says what applies here */
    int list;           /* rows with details instead of covers */
    int reveal;         /* the one to show after changing between both, -1 */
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

void library_restart(void); /* to the top, with nothing chosen */
void library_pick_toggle(int i);
/* What pressing a document does, whatever it is drawn as. */
void library_press(int i, int click, int over, int picking);

/* library_tools.c: order, filters and view */
void library_tools_load(void);
void library_tools_draw(R r);
ShelfFilter library_filter(void);
int library_filtered(void); /* by something else than words */
void library_filter_clear(void);
ShelfSort library_sort(int *reversed);
void library_sort_by(ShelfSort sort); /* again: the other way round */

/* library_list.c: the rows with details */
#define LIST_ROW 46.0f
void library_list_head(R r);
void library_list_row(int i, R r, int picking);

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
R library_bar_place(R r, int n);
void library_bar_draw(R r); /* what can be done with the chosen ones */
void library_delete_key(void);
void library_rename_key(void);

#endif
