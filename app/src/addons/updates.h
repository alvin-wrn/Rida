/*
 * New versions of the installed add-ons. The catalog is read when the app
 * starts and once a day after that; what is new is installed by itself, or only
 * told, as the reader prefers.
 */
#ifndef APP_UPDATES_H
#define APP_UPDATES_H

#include "addons/addons.h"

int updates_look(void);      /* whether it looks for them */
void updates_look_set(int on);
int updates_by_itself(void); /* whether it installs them */
void updates_by_itself_set(int on);

int updates_count(void); /* add-ons with a newer version waiting */
Addon *update_for(const Addon *installed); /* NULL = it is up to date */
void update_install(const Addon *installed);
void updates_install(void); /* all of them */
int updates_running(void);  /* several at once: one message for all */
void updates_step(void);    /* every frame */

#endif
