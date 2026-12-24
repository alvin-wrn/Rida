/* The version of the program, and the only place where it is written. The
 * properties of the file (app/res/app.rc) and the release are made from it. */
#ifndef APP_VERSION

#define APP_MAJOR 0
#define APP_MINOR 5
#define APP_PATCH 0

#define APP_TEXT_(n) #n
#define APP_TEXT(n) APP_TEXT_(n)
#define APP_VERSION APP_TEXT(APP_MAJOR) "." APP_TEXT(APP_MINOR) "." APP_TEXT(APP_PATCH)
#define APP_VERSION_W L"" APP_VERSION /* the rest follows the first */

#endif
