/* What the files of ui/ need from each other, and nobody else. */
#ifndef APP_UI_PARTS_H
#define APP_UI_PARTS_H

#include "ui/ui.h"

int pan_frame(void);   /* 1 while it is moving: nothing else gets the mouse */
void pan_draw(void);
void menus_draw(void); /* the menu or the question that is open */
int menus_open(void);
int toast_over(void);  /* the pointer is on the button of the message */
void ui_overlays(void);

extern u32 ui_area; /* textarea.c: the last one with the keyboard */
int word_before(const char *s, int i);
int word_after(const char *s, int i);
/* Cut, copy, paste: the choice arrives as the shortcut would. */
void edit_menu(int chosen);

#endif
