/* Reading aloud with the voices installed in Windows. UI thread only. */
#ifndef APP_SPEECH_H
#define APP_SPEECH_H

#include <stddef.h>

int speech_available(void);
void speech_say(const char *utf8); /* replaces what was being said */
void speech_stop(void);
/* The voice for what is said next: one of that language ("es"), or the usual one
 * if there is none or it is NULL. got (optional): the language it has, "es-ES". */
void speech_language(const char *wanted, char *got, size_t size);
int speech_talking(void);

#endif
