/* Preferences: a flat map of strings kept in settings.json. UI thread only. */
#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

void settings_load(void);
void settings_save(void);        /* writes now, if anything changed */
void settings_save_later(void);  /* called every frame: writes a moment after a change */

const char *setting(const char *key, const char *fallback);
double setting_num(const char *key, double fallback);
void setting_set(const char *key, const char *value); /* NULL removes */
void setting_set_num(const char *key, double v);
/* Calls fn for every key with that prefix; fn may not change settings. */
void setting_each(const char *prefix, void (*fn)(const char *key, const char *value, void *user), void *user);

#endif
