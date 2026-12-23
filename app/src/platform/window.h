/* The frameless window: messages in, frames out. */
#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct WindowEvents {
    void (*frame)(void);  /* build the interface with ui.* (called often) */
    void (*drop)(const wchar_t *path);
    int (*close)(void);   /* 0 keeps the window open */
} WindowEvents;

int window_create(const WindowEvents *ev, int width, int height, int resizable);
int window_loop(void);
HWND window_handle(void);
/* One window per data folder. If there is one already, hands it the document
 * (NULL = just show it) and returns 1: this process should end. */
int window_hand_over(u64 id, const wchar_t *document);
void window_claim(u64 id); /* this window is the one from now on */
void window_wake(void); /* any thread: run posted calls */
void window_title(const char *utf8);

/* Changes from the setup dialog to the main window. */
void window_reshape(int width, int height, int resizable);
/* Whether messages were attended since the last reset: false inside a function
 * that holds the thread, true if it shows a dialog. */
int window_pumped(int reset);
void window_minimize(void);
void window_toggle_maximize(void);
int window_is_maximized(void);
void window_close(void);
void window_toggle_fullscreen(void);
/* Lets what is behind show through the backgrounds, blurred or not. */
void window_translucency(float opacity, int blur);
int window_is_fullscreen(void);
int window_is_resizable(void);

#endif
