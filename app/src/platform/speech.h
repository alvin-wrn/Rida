/* Reading aloud with the voices installed in Windows. UI thread only. */
#ifndef APP_SPEECH_H
#define APP_SPEECH_H

int speech_available(void);
void speech_say(const char *utf8); /* replaces what was being said */
void speech_stop(void);
int speech_talking(void);

#endif
