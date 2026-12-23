/* Notes about what is read. What the files of the extension share. */
#ifndef NOTES_H
#define NOTES_H

#include "kit/base.h"
#include "rida/extension.h"

#define COLORS 6
#define TITLE_SIZE 200
#define COMMENT_SIZE 65536

typedef enum Scope { PASSAGE, PAGE, WHOLE } Scope; /* a quote, a place, the document */

typedef struct Note {
    u32 id;
    Scope scope;
    char *path, *doc, *author; /* the document: UTF-8, "" if unknown */
    char *where;               /* what to call the place: "12", "34%" */
    char *title, *quote, *comment;
    RidaAnchor at;
    int rough;                 /* only the page is known: it comes from version 1.0.0 */
    int color;
    double made, changed;      /* seconds since 1970, 0 = unknown */
    double gone;               /* since when it is in the trash, 0 = it is not */
    int match;                 /* of the present search */
} Note;

extern const RidaApp *app;
extern Note *notes;
extern int count;
extern const u32 palette[COLORS];
extern int confirm, marks; /* settings */
extern int sorting, grouped;

const char *tr(const char *en, const char *es);
double now(void);

/* store.c */
void store_load(void);
void store_changed(void);   /* written a moment later, by a worker */
void store_flush(void);     /* now */
int store_failing(void);
const char *store_problem(void); /* what was wrong with the file when it was read, or NULL */
Note *note_new(void);
void note_free(Note *n);
Note *note_find(u32 id);

/* notes.c */
int here(const Note *n);    /* of the document that is open */
Note *note_create(Scope scope); /* about what is being read; NULL if nothing is */
void note_go(Note *n);
void note_refine(Note *n);  /* the exact place of a rough one */
void note_remove(u32 id);   /* to the trash */
void note_restore(u32 id);
void note_erase(u32 id);    /* for good */
int trash_count(const char *path); /* of one document, NULL = all */
void trash_empty(const char *path);
void trash_expire(void);    /* those that have been there for too long */
extern int trash_days;      /* setting; 0 = never */
void set_text(char **field, const char *value);

/* editor: one note at a time, in its card or in a panel over the page */
void edit_open(Note *n, int floating);
void edit_close(void);
int edit_is(const Note *n, int floating);
void edit_fields(const RidaUi *ui, Note *n, int floating);

/* views.c */
void views_add(void);
void note_name(const Note *n, char *out, size_t size);  /* one line */
void note_place(const Note *n, char *out, size_t size); /* "Page 12 - 3 Dec 2026" */

/* export.c */
void export_copy(const Note *n);
void export_file(const char *path); /* of one document, NULL = all */

/* marks.c: a small mark on the page beside each note */
void marks_start(void);

#endif
