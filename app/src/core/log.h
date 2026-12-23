#ifndef APP_LOG_H
#define APP_LOG_H

/* Appends to rida.log in the data folder. Any thread. File names of the reader's
 * documents must not be logged. */
void app_log(const char *fmt, ...);

#endif
