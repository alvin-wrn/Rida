/* Host of extension plugins: events, commands and views. UI thread only. */
#ifndef APP_EXTENSIONS_H
#define APP_EXTENSIONS_H

#include "rida/extension.h"
#include "ui/ui.h"

void extensions_start_all(void);
void extensions_stop_all(void);
void extension_start(const char *id);
void extension_stop(const char *id);
int extension_running(const char *id);

/* Sends to every extension; returns 1 if one of them handled it. */
int extensions_emit(const RidaEvent *event);
void extensions_emit_text(RidaEventType type, const char *text);

/* Commands registered for a place; also run by their shortcuts. */
typedef struct ExtCommand { const char *title, *icon; int selected, ext, index; } ExtCommand; /* icon: may be NULL */
int extension_commands(unsigned place, ExtCommand *out, int max);
void extension_run(ExtCommand c);
void extension_shortcuts(void);

typedef struct ExtView { const char *title, *icon, *key; int ext, index; } ExtView;
int extension_views(RidaViewPlace place, ExtView *out, int max);
/* Key of the view an extension asked to show, once; NULL if none. */
const char *extension_requested_view(void);
/* View drawn inside r with its own scrolling. */
void extension_view_draw(ExtView v, R r);
/* Settings of one extension; draws at (r.x, r.y) and returns the height used. */
float extension_settings_draw(const char *id, R r);

/* Floating views: views/reader_float.c places them over the document. */
typedef struct ExtFloat {
    int shown, placed; /* placed: `how` is already a point or a side */
    u32 order;
    RidaFloating how;
    int selection;     /* it is beside the selected text */
    float line;        /* height of the line it is beside */
    float h;           /* of what is in it, last time */
    float dx, dy;      /* moved by hand */
} ExtFloat;
ExtFloat *extension_float(ExtView v); /* NULL if it no longer exists */
float extension_float_draw(ExtView v, R r, float scroll);
void extension_float_closed(ExtView v); /* tells its owner */

/* Layers over the pages, the first ones below. */
typedef struct ExtLayer {
    const char *owner, *key; /* owner: for guard_enter */
    void (*draw)(void *user, const RidaPaint *p);
    int (*pointer)(void *user, RidaPointer *p); /* may be NULL */
    void *user;
} ExtLayer;
int extension_layers(ExtLayer *out, int max);

#endif
