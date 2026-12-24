/* The title that a file brings inside is often not one: programs leave there the
 * name of a draft, a label of a form, or nothing that says what it is. */
#ifndef APP_TITLES_H
#define APP_TITLES_H

/* Does it look like a title? `file`: the name of the file without its ending,
 * in UTF-8, which is what would be shown instead. */
int title_is_real(const char *title, const char *file);

#endif
