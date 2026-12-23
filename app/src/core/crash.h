/* If the app dies, the log says where. Nothing is sent anywhere. */
#ifndef APP_CRASH_H
#define APP_CRASH_H

void crash_init(void);
void crash_tell(void (*fn)(void)); /* called too, on the thread that crashed */

#endif
