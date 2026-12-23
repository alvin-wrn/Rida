/* Drawing and annotating over the pages. What the files of the extension share. */
#ifndef DRAW_H
#define DRAW_H

#include "kit/base.h"
#include "rida/extension.h"

typedef enum Tool { PEN, MARKER, LINE, ARROW, BOX, ELLIPSE, ERASER, NOTE, TOOLS } Tool;

#define COLORS 8 /* the first one is ink: dark or light, whatever the paper needs */
#define TITLE_SIZE 200
#define TEXT_SIZE 65536

/* Something on a page: a line of any shape, or a rectangle with a note. */
typedef struct Item {
    u32 id, rev;   /* rev goes up when it changes, so that it is painted again */
    int gone;      /* deleted, but undo can bring it back */
    int fresh;     /* not on disk yet */
    int loose;     /* could not be tied to the text yet; points are of the page */
    Tool tool;
    RidaAnchor at;
    int color;
    float opacity, width;
    u32 flags;     /* RIDA_STROKE_* */
    RidaPoint *pts; /* from the anchor. A note has two: its corners */
    int n;
    float box[4];
    char *title, *text; /* of a note */
    double time;
    /* where it is now */
    u32 layout;
    int page, found;
    RidaPlace place;
} Item;

typedef struct Doc {
    wchar_t *path; /* NULL = none open */
    Item *items;
    int n, cap;
    u32 next_id;
} Doc;

extern const RidaApp *app;
extern Doc doc;
extern const u32 palette[COLORS];
extern int hidden; /* the reader does not want to see the drawings now */

const char *tr(const char *en, const char *es);
double app_time(void); /* seconds since 1970 */

/* store.c: a file for each document, to which every change is added at once */
void store_open(const wchar_t *path);
void store_close(void);
void store_put(Item *it);               /* new, or changed */
void store_gone(const Item *it);        /* deleted or brought back */
void store_moved(const wchar_t *from, const wchar_t *to);
int store_failing(void);

/* shapes.c */
void shape_box(Item *it);
void shape_make(Item *it, Tool tool, float x0, float y0, float x1, float y1, int regular);
void shape_simplify(Item *it, float tolerance);
/* Does a line from a to b with that radius touch it? All in its own units. */
int shape_touched(const Item *it, float ax, float ay, float bx, float by, float radius);
/* What is left after rubbing along that line: pieces, each with its points. */
typedef struct Piece { RidaPoint *pts; int n; } Piece;
int shape_rub(const Item *it, float ax, float ay, float bx, float by, float radius, Piece *out, int max);

/* canvas.c */
typedef struct ToolState { int color; float width, opacity; } ToolState;
extern ToolState tools[TOOLS];
extern Tool tool;
extern int drawing, partial; /* partial: the eraser only takes what it touches */
void canvas_start(void);
void canvas_mode(int on);
void canvas_tool(Tool t);
void canvas_reset(void);        /* another document */
void canvas_draw(void *user, const RidaPaint *p);
int canvas_pointer(void *user, RidaPointer *p);
Item *item_new(Doc *d);
Item *item_find(u32 id);
void item_free(Item *it);
void items_locate(void);        /* page of each one, in the present layout */
int undo_can(int redo);
void undo_step(int redo);
/* Deletes these, as one step that can be undone. */
void items_remove(const u32 *ids, int n);
int removed_count(void);        /* by the last step, while it can be undone; 0 */

/* panel.c */
void panel_start(void);
void editor_open(Item *it);
void editor_close(void);        /* saves what was being written */
u32 editor_item(void);          /* 0 = none */
void tools_show(int on);

#endif
