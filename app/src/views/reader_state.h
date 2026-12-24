/* State shared by the files that make up the reading view. */
#ifndef APP_READER_STATE_H
#define APP_READER_STATE_H

#include "doc/document.h"
#include "doc/pagetext.h"
#include "library/books.h"
#include "views/reader.h"
#include "views/reading_style.h"

/* A page of the document. In a reflowable book it is a whole chapter. */
typedef struct Page {
    float w, h;      /* page units */
    int leaf;        /* its first leaf */
    u8 preparing, prepared;
    u8 *blank;       /* rows (half units) with nothing on them: where to cut */
    int nblank;
} Page;

/* What is placed on the screen: a page, or a slice of a chapter. */
typedef struct Leaf {
    int page, row;
    float y0, y1;    /* part of the page, page units */
    float x;         /* DIPs from the centre of the view */
    double y;        /* DIPs from the start of the document */
} Leaf;

/* One leaf, or two side by side. */
typedef struct Row {
    int first, n;
    double y;
    float h, w;
} Row;

typedef struct OutlineItem {
    char *title;
    int level, page;
    float y;
} OutlineItem;

typedef enum { FIT_NONE, FIT_WIDTH, FIT_PAGE } FitMode;
typedef enum { PANEL_CONTENTS, PANEL_MARKS, PANEL_HIGHLIGHTS, PANEL_TALKS, PANEL_EXTENSION } PanelTab;

typedef struct Reader {
    Document *doc;
    Book *book;
    wchar_t *path;      /* also set while opening and after an error */
    char title[300];
    int reflow;

    int opening, status; /* status: RidaStatus, -1 = no format for it */
    double opening_since;
    u32 serial;          /* identifies the latest request to open */
    char password[128];

    Page *pages;
    int n;
    Leaf *leaves;
    int nleaves, cleaves;
    Row *rows;
    int nrows, crows;
    int paged;           /* page by page instead of scrolling */
    int sheets;          /* chapters cut in sheets that scroll, apart from each other */
    double total;
    float zoom, font_scale;
    FitMode fit;
    double scroll, target;
    float scroll_x;
    int page;            /* the one being read */
    R view;              /* where pages are shown, last frame */
    float layout_w, layout_h;
    int relayout;        /* a new layout is on its way */
    double relayout_at;
    double look_again; /* when to check again a file that was not there */
    int gone;          /* times it was missing */

    /* place to restore once sizes are known */
    int anchor_page;
    float anchor_offset; /* fraction of the page height */
    double anchor_rest;  /* DIPs from there to the scroll: the margins and gaps of sheets */
    /* destination inside a chapter not laid out yet: until it is, its height
     * is a guess and so would be the place to scroll to */
    int goal_page;       /* -1 = none */
    float goal_y;        /* or, if goal_part >= 0, that fraction of the page */
    float goal_part;
    int goal_centered;

    OutlineItem *outline;
    int noutline, coutline;
    int outline_guessed; /* deduced from the size of the text */
    int sidebar;
    PanelTab tab;
    char panel[160];     /* key of the extension view, for PANEL_EXTENSION */
    UiScroll panel_scroll;
    int style_open;
    UiScroll style_scroll;

    TextPos sel_a, sel_b;
    int selecting, has_selection;
    R sel_bar;
    int editing;         /* highlight whose note is being written, -1 */

    int find_open, find_hit;
    char find[128];
    double find_at;      /* time to start searching, 0 = nothing to do */

    double active_at;    /* last sign of the reader being there */
    double shown_at;     /* bars stay a moment after it */
    int quiet;           /* a click on the page put everything but it away */
    float bars;          /* how much of the bars is showing, 0..1 */
    double toggle_at;    /* a click waiting to know that it is not a double one */
} Reader;

extern Reader rd;

/* reader_layout.c */
void reader_measure(void);               /* leaves and rows from sizes and zoom */
void reader_sizes_from_plugin(void);
void reader_anchor_save(void);
void reader_anchor_restore(void);
void reader_prepare(int page);
int reader_ready(int page);
void reader_fit(void);
void reader_zoom(float factor, float at_y);
void reader_check_layout(void);
void reader_style_changed(int typography);
R reader_leaf_rect(const Leaf *l);       /* on screen */
R reader_page_rect(const Leaf *l);       /* the whole page, of which l is a part */
R reader_sheet_rect(const Leaf *l);      /* the paper l is on, with its margins */
void reader_layout_size(float view_w, float view_h, float *w, float *h); /* room for the text of a page */
int reader_row_at(double y);
int reader_last_row(void);               /* last one on screen */
double reader_locate(int page, float y);
void reader_turn(int rows);
void reader_go_centered(int page, float y);
void reader_go_part(int page, float part); /* fraction of the page, at once */
/* Pages for a fixed document; screens for one that adapts to the window. */
void reader_place(int *now, int *total);
void reader_go_place(int place);
u32 reader_paper(void);
void reader_layout_params(RidaLayout *l);

/* reader_flow.c: follows the text when pages are shared out again. The place
 * is where the reader was before. */
void reader_flow_check(int page, float part);
/* Characters before each page, *n pages. NULL while they are being counted. */
const int *reader_flow_starts(int *n);

/* reader.c */
void reader_outline_reload(void); /* its heights belong to a layout */

/* reader_panel.c, reader_style.c */
void reader_panel_draw(R r);
void reader_contents_draw(R r); /* reader_contents.c */
void reader_style_draw(R r);

/* reader_bar.c */
void reader_toolbar_draw(R r);
void reader_find_draw(R r);
void reader_find_show(int hit);
void reader_read_aloud(int on);
/* Instead of what was being read. language and got: as in speech_language. */
void reader_say(const char *text, const char *language, char *got, size_t size);
void reader_chip_draw(R r, float show); /* reader_chip.c */
void reader_overlay_set(int i, R r);
#define READER_HOLES 6
R reader_overlay_hole(int i); /* floating bars, so that the page ignores clicks there */

/* reader_input.c */
void reader_keys(void);
void reader_mouse(R r);
void reader_find_open(void);
void reader_full_screen(void);
void reader_toggle_bars(void); /* every frame */
void reader_jump(int page, float y); /* a reader_go that can be undone */
int reader_can_return(void);
void reader_return(void);
int reader_can_forward(void); /* after having returned */
void reader_forward(void);

/* reader_marks.c */
void reader_selection_draw(void);
void reader_selected(void); /* the selection changed: tell the extensions */
void reader_select_none(void);
void reader_select_all(void);
void reader_copy(void);
int reader_highlight_at(TextPos p); /* index, -1 */
void reader_highlight(int color); /* the selection; -1 = as the last one */
void reader_highlight_keep(const Highlight *h); /* takes its texts */
int reader_selection_spot(Highlight *out);     /* place and text; 0 = nothing there */
int reader_spot_draw(Highlight *h, u32 color, R *last, R *all); /* 0 = not on the screen; all: NULL or what it takes */
int reader_spot_has(Highlight *h, TextPos p);
void reader_highlight_remove(int i); /* with a chance to regret it */
void reader_bookmark_toggle(void);
void reader_bookmark_remove(int i);
int reader_bookmark_here(void); /* index, -1 */
extern const u32 highlight_colors[4];

/* reader_layers.c: what extensions put on the page */
void reader_layers_begin(R r);          /* before anything else gets the keys or the mouse */
void reader_layers_draw(const Leaf *l); /* over a page, already clipped to it */
void reader_layers_end(void);           /* when everything else is drawn */
void reader_layers_leave(void);         /* the document is about to be closed */
/* 1: a layer took the mouse; 2: one has something there, and chose the pointer */
int reader_layers_mouse(const Leaf *l, u32 id, int inside);
int reader_layers_click(const Leaf *l);
u32 reader_layout_no(void); /* changes when text goes to other places */
int reader_layout_epoch(void); /* of the document, for the layout on the screen */

/* reader_float.c. stays: those that pressing elsewhere does not close, or the others */
void reader_float_begin(R r);
void reader_float_end(void);
int reader_float_open(int stays);
void reader_float_close(int stays);
int reader_float_beside_selection(void);

/* reader_menu.c */
void reader_menu(int highlight, const char *uri); /* -1, NULL: nothing special under the pointer */

/* reader_anchor.c */
void reader_visit_step(void);
void reader_flash_draw(const Leaf *l);

#endif
