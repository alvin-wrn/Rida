#ifndef APP_PATHS_H
#define APP_PATHS_H

#include <wchar.h>

/* `override` comes from --data; NULL uses %APPDATA%\Rida. */
void paths_init(const wchar_t *override);
const wchar_t *path_data_dir(void);
const wchar_t *path_exe_dir(void);

/* Results are freed with k_free. */
wchar_t *path_join(const wchar_t *dir, const wchar_t *name);
wchar_t *path_join_utf8(const wchar_t *dir, const char *name);
wchar_t *path_parent(const wchar_t *path); /* NULL at a drive root */
wchar_t *path_dup(const wchar_t *path);

const wchar_t *path_file_name(const wchar_t *path);
/* Extension in lower case without the dot, "" if none. */
void path_extension(const wchar_t *path, char *out, int size);
int path_make_dirs(const wchar_t *dir);
/* Deletes a folder made by the app and what is in it. Refuses anything outside
 * the data folder. */
int path_remove_tree(const wchar_t *dir);

#endif
