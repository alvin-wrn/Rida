/* Sections of the settings that have a file of their own. Each draws from y and
 * returns where it ends. */
#ifndef APP_SETTINGS_PARTS_H
#define APP_SETTINGS_PARTS_H

#include "ui/ui.h"

float settings_heading(R r, float y, const char *title, const char *hint);
float settings_performance(R r, float y);
float settings_web(R r, float y);
float settings_ai(R r, float y);

float settings_place(R r, float y);

/* settings_more.c */
float settings_font(R r, float y);
float settings_delete(R r, float y);
float settings_updates(R r, float y);
float updates_banner(R r, float y); /* also in the add-ons */

#endif
