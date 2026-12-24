/*
 * What Rīdā remembers about each document: where it was left, how long it was
 * read, what the reader corrected, marked or highlighted. Kept in books.json.
 *
 * The documents themselves are never modified: corrected titles and authors
 * live here. UI thread only; a Book lives until the app closes.
 */
#ifndef APP_BOOKS_H
#define APP_BOOKS_H

#include "kit/base.h"

typedef struct Bookmark {
    int page;
    float offset; /* fraction of the page height */
    u64 time;
    char *label;
} Bookmark;

/* Ends are counted in characters of the page, spaces excluded, so they survive
 * a change of font or width. */
typedef struct Highlight {
    int page_a, a, page_b, b;
    int color;
    u64 time;
    char *text, *note;
    /* where it is in the present layout; kept by the reading view */
    int seen_a, run_a, ch_a, seen_b, run_b, ch_b;
} Highlight;

typedef struct BookCounts {
    u64 stamp; /* version of the file that was counted, 0 = never */
    double pages, paragraphs, words, letters;
} BookCounts;

typedef struct Book {
    wchar_t *path;
    u64 size, modified;
    u64 added, opened, finished; /* seconds since 1970, 0 = never */
    int times;
    double seconds; /* spent reading */
    int page, pages;
    float offset, zoom, progress; /* progress 0..1 */
    int *starts, nstarts; /* characters before each page, and in all; see reader_flow.c */
    int favorite;
    int missing;     /* could not be read last time; not saved */
    u64 trashed;     /* since when it is in the trash, 0 = it is not */
    int deleted;     /* from here, for good; until the file appears again */
    int *in, nin, cin; /* collections */
    int picked;      /* chosen in the library; not saved */
    /* the reader's own, NULL if untouched */
    char *title, *author, *series, *tags, *comment;
    char *sections;  /* open branches of the contents; see reader_contents.c */
    /* what the file says; valid for `file_stamp` */
    u64 file_stamp;
    char *file_title, *file_author, *file_series, *file_date;
    BookCounts counts;
    Bookmark *marks;
    int nmarks, cmarks;
    Highlight *highlights;
    int nhighlights, chighlights;
} Book;

typedef struct ReadDay { int date; double seconds; } ReadDay; /* date: yyyymmdd, local */

void books_load(void);
void books_save(void);       /* now, waiting for it: only when closing */
void books_save_later(void); /* every frame: writes a while after a change */
void books_changed(void);
u32 books_version(void); /* goes up with each change */

Book *book_find(const wchar_t *path);
Book *book_get(const wchar_t *path); /* creates it */
int books_count(void);
Book *books_at(int i);
/* A file appeared: if it is one we knew under another path, that one follows. */
Book *book_appeared(const wchar_t *path, u64 size, u64 modified, int known_before);
void book_set_path(Book *b, const wchar_t *path);
u64 book_stamp(const Book *b);

void book_set(char **field, const char *value); /* empty = back to untouched */
/* Best title there is: corrected, from the file (see titles.h), or file name. */
void book_title(const Book *b, char *out, size_t size);
const char *book_author(const Book *b);
const char *book_series(const Book *b);

void book_add_time(Book *b, double seconds);
int books_days(const ReadDay **d); /* oldest first */
u64 time_now(void);
int date_of(u64 time);           /* yyyymmdd, local */
int date_shift(int days_ago);

#endif
