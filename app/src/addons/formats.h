/* The installed format plugins and the file extensions they declare. */
#ifndef APP_FORMATS_H
#define APP_FORMATS_H

#include "rida/format.h"

/* Rebuilds the table from the installed add-ons. UI thread. */
void formats_update(void);

/* Any thread. */
int format_knows(const char *extension);
/* Loads the plugin the first time. NULL if there is none or it is broken. */
const RidaFormat *format_for(const char *extension);
/* "PDF": name of the format for an extension, "" if unknown. */
void format_label(const char *extension, char *out, int size);
const RidaHost *format_host(void);

#endif
