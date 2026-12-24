/* Being the program that opens documents. Windows does not let a program choose
 * itself: it can only be in the list, and lead to the page where the reader
 * chooses. All of it is under HKEY_CURRENT_USER and can be taken back.
 * UI thread. */
#ifndef APP_DEFAULTS_H
#define APP_DEFAULTS_H

/* A format, and what opens it now. */
typedef struct DefaultRow {
    char name[64], extensions[80];
    char program[96]; /* "" = none */
    int ours;         /* all its extensions */
} DefaultRow;

/* From now on what is registered is kept up to date: another folder, other formats. */
void defaults_start(void);
void defaults_formats_changed(void);
int defaults_rows(const DefaultRow **v); /* as they were a moment ago; looks again by itself */
int defaults_registered(void);
int defaults_busy(void);
void defaults_choose(void); /* registers it and opens the page of Windows */
void defaults_forget(void);

#endif
