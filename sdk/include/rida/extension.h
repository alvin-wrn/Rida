/*
 * Rīdā extension plugin ABI.
 *
 * An extension is a DLL that reacts to what happens in the reader (a file is
 * opened, text is selected, the page changes...) and adds commands of its own.
 * It exports one function, `rida_extension_entry`.
 *
 * Threading    Every callback runs on the UI thread and must return quickly.
 *              Do slow work on your own thread, or with RidaApp.run_async.
 *              RidaApp functions may only be called from the UI thread, except
 *              post and log, which can be called from anywhere.
 * Versioning   The ABI number only changes when compatibility breaks. New
 *              events and functions are added at the end: check struct_size
 *              (RIDA_HAS) before using one your minimum version may lack, and
 *              ignore events you do not know.
 * Trust        An extension is native code with the same rights as the app.
 */
#ifndef RIDA_EXTENSION_H
#define RIDA_EXTENSION_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RIDA_EXTENSION_ABI 1u

/* True when `table` is new enough to contain `member`. */
#define RIDA_HAS(table, member) \
    ((table)->struct_size >= (uint32_t)((const char *)(&(table)->member + 1) - (const char *)(table)))

typedef enum RidaEventType {
    RIDA_EVENT_APP_READY = 1,      /* main window shown */
    RIDA_EVENT_APP_CLOSING,
    RIDA_EVENT_DOCUMENT_OPENED,    /* path, title, page_count */
    RIDA_EVENT_DOCUMENT_CLOSED,    /* path */
    RIDA_EVENT_DOCUMENT_CHANGED,   /* path: modified on disk and reloaded */
    RIDA_EVENT_PAGE_CHANGED,       /* page, page_count */
    RIDA_EVENT_SELECTION_CHANGED,  /* text (empty when cleared), page */
    RIDA_EVENT_ZOOM_CHANGED,       /* value */
    RIDA_EVENT_THEME_CHANGED,      /* text: theme id */
    RIDA_EVENT_LANGUAGE_CHANGED,   /* text: language id */
    RIDA_EVENT_LIBRARY_CHANGED,    /* files added, removed or modified */
    RIDA_EVENT_LINK_ACTIVATED,     /* text: uri. Return 1 to handle it yourself */
    RIDA_EVENT_KEY,                /* key, modifiers. Return 1 to consume it */
    RIDA_EVENT_DOCUMENT_MOVED,     /* path: the new one; text: the old one. Renamed too */
    RIDA_EVENT_LAYOUT_CHANGED,     /* text went to other places: find your anchors again */
    RIDA_EVENT_VIEW_CLOSED         /* text: id of a floating view of yours that was closed
                                    * by the reader. Only its owner is told */
} RidaEventType;

enum { RIDA_MOD_CTRL = 1, RIDA_MOD_SHIFT = 2, RIDA_MOD_ALT = 4 };

/* Fields that do not apply to an event are zero / NULL. Strings are UTF-8 and
 * only valid during the callback. */
typedef struct RidaEvent {
    uint32_t struct_size;
    RidaEventType type;
    const wchar_t *path;
    const char *title;
    const char *text;
    int page; /* from 0 */
    int page_count;
    float value;
    int key; /* Windows virtual key code */
    int modifiers;
} RidaEvent;

typedef enum RidaCommandPlace {
    RIDA_PLACE_MENU = 1,     /* the application menu */
    RIDA_PLACE_SELECTION = 2, /* the bar shown over selected text */
    RIDA_PLACE_READER = 4    /* the lower bar of the reader; needs an icon */
} RidaCommandPlace;

typedef struct RidaCommand {
    const char *id;    /* unique inside the extension */
    const char *title; /* UTF-8, already in the user's language */
    uint32_t places;   /* RidaCommandPlace flags */
    int key, modifiers; /* optional shortcut, 0 = none */
    void (*run)(void *user);
    void *user;
} RidaCommand;

/* ---- user interface ----
 *
 * A view is a function that describes its controls from top to bottom every time
 * it is drawn; there are no control objects to create or update. The app draws
 * them, so they follow the theme and the keyboard like everything else:
 *
 *     static void build(void *user, const RidaUi *ui) {
 *         ui->heading(ui->ctx, "Word count");
 *         ui->text(ui->ctx, summary);
 *         if (ui->button(ui->ctx, "Count again")) recount();
 *     }
 *
 * Functions with a value return 1 when the reader has just changed it. Labels
 * identify the control: append "##something" to tell apart two equal ones. */
typedef struct RidaUi {
    uint32_t struct_size;
    void *ctx;
    float width; /* available, in CSS pixels */

    void (*heading)(void *ctx, const char *text);
    void (*text)(void *ctx, const char *text);  /* wraps */
    void (*muted)(void *ctx, const char *text); /* secondary text, wraps */
    /* Controls between begin and end share a container set apart by its tone.
     * The interface has no borders or divider lines, by design. */
    void (*group_begin)(void *ctx);
    void (*group_end)(void *ctx);
    void (*space)(void *ctx, float height);
    int (*button)(void *ctx, const char *label);
    int (*list_item)(void *ctx, const char *title, const char *detail, int selected);
    int (*toggle)(void *ctx, const char *label, int *on);
    int (*choice)(void *ctx, const char *label, const char *const *options, int count, int *index);
    int (*number)(void *ctx, const char *label, float *value, float min, float max, float step);
    int (*text_field)(void *ctx, const char *label, char *buf, int size);
    /* Colour swatch strip, for highlighters and the like. */
    int (*color)(void *ctx, const char *label, const uint32_t *argb, int count, int *index);

    /* ---- since 1.1; check with RIDA_HAS(ui, focus) ---- */

    float height; /* visible, in CSS pixels; 0 when the view just grows (settings) */
    /* Controls side by side, one per width. A width of 0 takes what is left.
     * With NULL and 0 each control is as wide as it needs. In both cases, those
     * that do not fit go on in another line. Text in a row is a single line, and
     * space() leaves one of the widths empty. */
    void (*row_begin)(void *ctx, const float *widths, int count);
    void (*row_end)(void *ctx);
    /* Several flows side by side; widths as above, 6 at most. No nesting. */
    void (*columns_begin)(void *ctx, const float *widths, int count);
    void (*column_next)(void *ctx);
    void (*columns_end)(void *ctx);
    /* A part of the view with its own scrolling; height 0 = down to the end of what
     * is seen. No nesting. */
    void (*scroll_begin)(void *ctx, const char *id, float height);
    void (*scroll_end)(void *ctx);
    /* A coloured mark at the left of the group that is open. */
    void (*group_color)(void *ctx, uint32_t argb);
    /* svg: path data in a 24x24 box, stroked. The tip says what it does. */
    int (*icon_button)(void *ctx, const char *id, const char *svg, const char *tip, int selected);
    int (*slider)(void *ctx, const char *label, float *value, float min, float max);
    /* Several lines, with selection, clipboard and undo. It grows with the text
     * from `lines` up to three times as many, and then scrolls. */
    int (*text_area)(void *ctx, const char *label, char *buf, int size, int lines);
    /* Text that wraps and can be pressed. max_lines 0 = all of it. */
    int (*passage)(void *ctx, const char *id, const char *text, int max_lines);
    /* Takes a key (virtual key code, RIDA_MOD_*) if it was pressed. Ask after
     * the controls that may want it. */
    int (*key)(void *ctx, int key, int modifiers);
    /* Puts the keyboard in the text field or area with that label. */
    void (*focus)(void *ctx, const char *label);
} RidaUi;

typedef enum RidaViewPlace {
    RIDA_VIEW_SIDEBAR = 1, /* a tab in the reader's side panel */
    RIDA_VIEW_SETTINGS,    /* the extension's own settings, inside Plugins */
    RIDA_VIEW_PAGE,        /* a full page, reached from the main navigation */
    RIDA_VIEW_FLOATING     /* a small panel over the document: see RidaFloating */
} RidaViewPlace;

typedef struct RidaView {
    const char *id;    /* unique inside the extension */
    const char *title; /* UTF-8, already in the user's language */
    RidaViewPlace place;
    const char *icon;  /* SVG path data in a 24x24 box, stroked; may be NULL */
    void (*build)(void *user, const RidaUi *ui);
    void *user;
} RidaView;

/* ---- floating views ----
 *
 * Shown with show_floating (or show_view: beside the selection), hidden with
 * hide_view. The reader closes them with Esc or by pressing elsewhere, and can
 * drag them by any empty part. */
typedef enum RidaFloatPlace {
    RIDA_FLOAT_SELECTION = 0, /* beside the selected text */
    RIDA_FLOAT_POINT,         /* beside a point of a page */
    RIDA_FLOAT_TOP,
    RIDA_FLOAT_LEFT,
    RIDA_FLOAT_RIGHT
} RidaFloatPlace;

typedef struct RidaFloating {
    uint32_t struct_size;
    int where;  /* RidaFloatPlace */
    int page;   /* RIDA_FLOAT_POINT */
    float x, y; /* page units */
    float width; /* CSS pixels, 0 = 320 */
    int stays;  /* pressing elsewhere does not close it: for tools */
} RidaFloating;

/* ---- places that follow the text ----
 *
 * Page numbers and coordinates are only good while the layout is the same. In a
 * book that adapts, another font or window moves everything; an anchor remembers
 * the character it is next to instead. Save its fields as they are.
 *
 * Page units are CSS pixels (1/96 inch) from the top-left corner of the page. */
typedef struct RidaAnchor {
    int page;     /* a whole chapter in books that adapt */
    int index;    /* characters of the page before it, blanks excluded;
                   * -1: dx, dy are plain coordinates of the page */
    int chars;    /* the same from the start of the document, for formats that
                   * share out the text in pages again; -1 when not needed */
    float dx, dy; /* from the top-left corner of that character */
    float unit;   /* height of its line (or width of the page, without text)
                   * when it was made, to tell how much things grew */
} RidaAnchor;

typedef struct RidaPlace {
    int page;
    float x, y;
    float scale; /* how much bigger the text is now than when it was made */
} RidaPlace;

/* ---- page layers ----
 *
 * A layer draws over the pages and may take the mouse. `draw` is called for
 * every page on the screen each time the window is drawn, so it must only
 * describe: what has not changed is not painted again. */
typedef struct RidaPoint { float x, y, w; } RidaPoint; /* w: width there, 1 = the stroke's */

enum {
    RIDA_STROKE_SMOOTH = 1, /* a curve through the points instead of straight lines */
    RIDA_STROKE_CLOSED = 2  /* the last point is joined to the first */
};

/* A line with round ends and joins. A stroke is a single shape: where it crosses
 * itself it is not darker. Each point goes to (x, y) + point * scale. */
typedef struct RidaStroke {
    uint32_t struct_size;
    uint32_t flags;
    const RidaPoint *points;
    int count;
    uint32_t argb;
    float width;
    float x, y, scale; /* scale 0 = 1 */
    /* A number of your own for these points. With it they are not looked at while
     * it stays the same, which matters with thousands of strokes; then `box`
     * (x0, y0, x1, y1, without the width) is required and the points must remain
     * in memory until draw returns. 0: they are copied. */
    uint64_t key;
    float box[4];
} RidaStroke;

/* Everything in page units and clipped to the page. Rectangles go below the
 * strokes of the same layer; icons and texts, above. */
typedef struct RidaPaint {
    uint32_t struct_size;
    void *ctx;
    int page;
    float width, height;  /* of the page */
    float x0, y0, x1, y1; /* the part that can be seen */
    float zoom;           /* CSS pixels on the screen for each page unit */
    uint32_t paper;       /* colour of the page */
    uint32_t layout;      /* changes when text goes to other places */
    void (*stroke)(void *ctx, const RidaStroke *s);
    void (*rect)(void *ctx, float x, float y, float w, float h, float radius, uint32_t argb);
    /* x, y: its centre. size in CSS pixels, so it does not grow with the page */
    void (*icon)(void *ctx, const char *svg, float x, float y, float size, uint32_t argb);
    /* One line inside a rectangle, cut if it does not fit. */
    void (*text)(void *ctx, float x, float y, float w, float h, const char *utf8, uint32_t argb);
} RidaPaint;

typedef enum RidaPointerType {
    RIDA_POINTER_HOVER = 1, /* 1: something of yours is there. page is -1 once it leaves */
    RIDA_POINTER_DOWN,      /* 1 to take the press: MOVE, UP or CANCEL follow */
    RIDA_POINTER_MOVE,
    RIDA_POINTER_UP,
    RIDA_POINTER_CANCEL,    /* the press ended in no way of its own: undo it */
    RIDA_POINTER_CLICK,     /* pressed and released on the spot, and nobody took the
                             * press: selecting text can start there. 1 to handle it */
    RIDA_POINTER_END        /* capture_pointer was undone: Esc, another layer, or the
                             * document was closed */
} RidaPointerType;

typedef enum RidaCursor { RIDA_CURSOR_DEFAULT, RIDA_CURSOR_ARROW, RIDA_CURSOR_HAND, RIDA_CURSOR_TEXT, RIDA_CURSOR_CROSS } RidaCursor;

typedef struct RidaPointer {
    uint32_t struct_size;
    int type; /* RidaPointerType */
    int page; /* the one where the press began, even if it went out of it */
    float x, y; /* page units */
    float zoom;
    int modifiers;
    int clicks; /* 2 = double */
    /* answers, optional */
    int cursor;      /* RidaCursor */
    const char *tip; /* shown beside the pointer; must outlive the call */
} RidaPointer;

typedef struct RidaLayer {
    uint32_t struct_size;
    const char *id; /* unique inside the extension */
    void (*draw)(void *user, const RidaPaint *paint);
    int (*pointer)(void *user, RidaPointer *pointer); /* may be NULL */
    void *user;
} RidaLayer;

typedef struct RidaApp {
    uint32_t abi;
    uint32_t struct_size;
    void *ctx; /* pass it back to every function */

    void (*log)(void *ctx, const char *utf8);
    /* Small message at the bottom of the window. */
    void (*notify)(void *ctx, const char *utf8);
    void (*add_command)(void *ctx, const RidaCommand *command);
    void (*remove_command)(void *ctx, const char *id);

    /* Runs fn on the UI thread, soon. Any thread may call it. */
    void (*post)(void *ctx, void (*fn)(void *user), void *user);
    /* Runs `work` on a worker thread and then `done` (optional) on the UI. */
    void (*run_async)(void *ctx, void (*work)(void *user), void (*done)(void *user), void *user);

    /* Current document. Text getters write at most `size` bytes, terminated,
     * and return the full length needed, like snprintf. */
    int (*document_open)(void *ctx, const wchar_t *path);
    const wchar_t *(*document_path)(void *ctx); /* NULL if none */
    int (*page_current)(void *ctx);
    int (*page_count)(void *ctx);
    void (*page_go)(void *ctx, int page);
    int (*selection_text)(void *ctx, char *buf, int size);
    int (*page_text)(void *ctx, int page, char *buf, int size);

    const char *(*language)(void *ctx); /* "en", "es"... */
    int (*theme_color)(void *ctx, const char *name, uint32_t *argb);
    void (*clipboard_set)(void *ctx, const char *utf8);

    /* Private key/value storage, kept between sessions. */
    int (*setting_get)(void *ctx, const char *key, char *buf, int size);
    void (*setting_set)(void *ctx, const char *key, const char *value);

    /* Views of the extension. Adding one with an existing id replaces it. */
    void (*add_view)(void *ctx, const RidaView *view);
    void (*remove_view)(void *ctx, const char *id);
    void (*show_view)(void *ctx, const char *id);
    /* Draws again soon: call it when what a view shows has changed. */
    void (*redraw)(void *ctx);

    /* ---- since 1.1; check with RIDA_HAS(app, data_dir) ---- */

    /* A command with an icon is drawn as such, with its title as a tip. */
    void (*set_command_icon)(void *ctx, const char *id, const char *svg);
    void (*set_command_state)(void *ctx, const char *id, int selected);

    void (*show_floating)(void *ctx, const char *id, const RidaFloating *how); /* how: NULL = beside the selection */
    void (*hide_view)(void *ctx, const char *id);

    /* Adding a layer with an existing id replaces it. */
    void (*add_layer)(void *ctx, const RidaLayer *layer);
    void (*remove_layer)(void *ctx, const char *id);
    /* While on, every press on a page is for that layer: drawing. Esc ends it. */
    void (*capture_pointer)(void *ctx, const char *layer_id, int on);

    /* Anchors. All return 0 (anchor_page, -1) while the answer is not known: the
     * text is still being read. Ask again the next time you draw. */
    int (*anchor_make)(void *ctx, int page, float x, float y, RidaAnchor *out);
    int (*anchor_page)(void *ctx, const RidaAnchor *a); /* cheap: filter with it first */
    /* Also brings the anchor up to date with the present layout. */
    int (*anchor_find)(void *ctx, RidaAnchor *a, RidaPlace *out);
    int (*selection_anchor)(void *ctx, RidaAnchor *start, RidaAnchor *end); /* end may be NULL */
    int (*view_anchor)(void *ctx, RidaAnchor *out); /* the top of what is on the screen */
    /* What to call a place when talking to the reader: "12" for page 12, or
     * "34%" in books that adapt, which have no numbered pages. */
    int (*place_label)(void *ctx, const RidaAnchor *a, char *buf, int size);
    /* Opens it, or uses it if it is open, and goes to the exact place. */
    int (*document_open_at)(void *ctx, const wchar_t *path, const RidaAnchor *at);

    /* About the document that is open. key: "title", "author", "series" (as the
     * reader corrected them) or "format" ("epub"). Returns its length, 0 = unknown. */
    int (*document_info)(void *ctx, const char *key, char *buf, int size);
    /* Runs fn on the UI thread after a time. */
    void (*post_later)(void *ctx, int milliseconds, void (*fn)(void *user), void *user);
    /* A folder for the files of the extension. Updating does not touch it, nor
     * does removing the extension: what the reader wrote is theirs. */
    const wchar_t *(*data_dir)(void *ctx);
} RidaApp;

typedef struct RidaExtension {
    uint32_t abi;
    uint32_t struct_size;
    const char *id; /* must equal the id in plugin.json */
    const char *version;
    /* Return 0 to refuse to load. `app` stays valid until unload returns. */
    int (*load)(const RidaApp *app);
    void (*unload)(void);
    /* Return 0 unless the event says otherwise. */
    int (*event)(const RidaEvent *event);
} RidaExtension;

typedef const RidaExtension *(*RidaExtensionEntry)(uint32_t host_abi);

#define RIDA_EXTENSION_ENTRY_NAME "rida_extension_entry"
#ifdef RIDA_PLUGIN_BUILD
__declspec(dllexport) const RidaExtension *rida_extension_entry(uint32_t host_abi);
#endif

#ifdef __cplusplus
}
#endif
#endif
