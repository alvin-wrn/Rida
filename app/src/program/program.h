/*
 * New versions of Rīdā itself. It looks for one when it opens and once a day; the
 * new one takes the place of the file on the disk and is used from the next time,
 * so nothing is interrupted. UI thread only.
 */
#ifndef APP_PROGRAM_H
#define APP_PROGRAM_H

#include <wchar.h>

typedef enum {
    PROGRAM_UNKNOWN,   /* it has not looked yet */
    PROGRAM_LOOKING,
    PROGRAM_NO_ANSWER,
    PROGRAM_LATEST,
    PROGRAM_FOUND,     /* there is one, and it waits for the reader */
    PROGRAM_GETTING,
    PROGRAM_FAILED,    /* it did not arrive, or not as it should be */
    PROGRAM_CLOSED,    /* the folder of the program cannot be written */
    PROGRAM_READY      /* in place: used from the next time */
} ProgramState;

/* For development: app.json from another address or folder. */
void program_location(const char *location);

int program_look_on(void); /* whether it looks for them */
void program_look_set(int on);
int program_by_itself(void); /* whether it installs them */
void program_by_itself_set(int on);

ProgramState program_state(void);
const char *program_version(void); /* the new one, "" if none */
int program_waiting(void);         /* there is something for the reader to do */
void program_look(void);           /* now */
void program_get(void);
void program_news(void);           /* its page, in the browser */
void program_step(void);           /* every frame */

/* Closes the app and opens it again, with the document that is being read. */
void program_restart(void);
void program_again(int argc, wchar_t **argv); /* at the very end: does it, if that was asked */
void program_wait(const wchar_t *process);    /* the new one lets the old one end first */

#endif
