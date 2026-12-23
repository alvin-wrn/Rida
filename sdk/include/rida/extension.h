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
    RIDA_EVENT_DOCUMENT_MOVED      /* path: the new one; text: the old one. Renamed too */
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
    RIDA_PLACE_SELECTION = 2 /* the bar shown over selected text */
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
} RidaUi;

typedef enum RidaViewPlace {
    RIDA_VIEW_SIDEBAR = 1, /* a tab in the reader's side panel */
    RIDA_VIEW_SETTINGS,    /* the extension's own settings, inside Plugins */
    RIDA_VIEW_PAGE         /* a full page, reached from the main navigation */
} RidaViewPlace;

typedef struct RidaView {
    const char *id;    /* unique inside the extension */
    const char *title; /* UTF-8, already in the user's language */
    RidaViewPlace place;
    const char *icon;  /* SVG path data in a 24x24 box, stroked; may be NULL */
    void (*build)(void *user, const RidaUi *ui);
    void *user;
} RidaView;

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
