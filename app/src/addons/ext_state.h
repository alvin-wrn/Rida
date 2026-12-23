/* What an extension has registered. Shared by extensions.c and ext_api.c. */
#ifndef APP_EXT_STATE_H
#define APP_EXT_STATE_H

#include "addons/ext_ui.h"
#include "addons/extensions.h"

typedef struct Command {
    char *id, *title, *icon;
    unsigned places;
    int key, mods, selected;
    void (*run)(void *);
    void *user;
} Command;

typedef struct View {
    char *id, *title, *icon, *key;
    RidaViewPlace place;
    void (*build)(void *, const RidaUi *);
    void *user;
    UiScroll scroll;
    ExtFloat floating;
} View;

typedef struct Layer {
    char *id, *key;
    void (*draw)(void *, const RidaPaint *);
    int (*pointer)(void *, RidaPointer *);
    void *user;
} Layer;

typedef struct Ext {
    char id[64];
    int running;
    const RidaExtension *api;
    RidaApp app;
    Command commands[32];
    int ncommands;
    View views[16];
    int nviews;
    Layer layers[8];
    int nlayers;
    wchar_t *data;
} Ext;

/* Fills the table of functions of an extension. */
void ext_api(Ext *e);
/* Removes everything it had registered. */
void ext_forget(Ext *e);

#endif