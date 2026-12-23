/* Quotes, in lists that are the same for every document. */
#ifndef QUOTES_H
#define QUOTES_H

#include "kit/base.h"
#include "rida/extension.h"

#define NAME_SIZE 120
#define COMMENT_SIZE 65536

typedef struct List { u32 id; char *name; double gone; } List; /* gone: since when it is in the trash, 0 = it is not */

typedef struct Quote {
    u32 id;
    char *path, *doc, *author, *where; /* where it comes from */
    char *text, *comment;
    u32 *in; /* lists it is in, perhaps none that is still there */
    int n, cap;
    RidaAnchor at;
    double made; /* seconds since 1970 */
    double gone;
    int match;
} Quote;

extern const RidaApp *app;
extern Quote *quotes;
extern int count;
extern List *lists;
extern int nlists;

const char *tr(const char *en, const char *es);
void set_text(char **field, const char *value);

/* store.c */
void store_load(void);
void store_changed(void); /* written a moment later, by a worker */
void store_flush(void);   /* now */
int store_failing(void);
const char *store_problem(void); /* what was wrong with the file when it was read, or NULL */
List *list_new(u32 id, const char *name); /* id 0 = a new one */
List *list_find(u32 id);
Quote *quote_new(void);
void quote_free(Quote *q);
Quote *quote_find(u32 id);

/* quotes.c */
List *list_named(const char *name); /* creates it if there is none with that name */
int list_size(u32 id);
int in_list(const Quote *q, u32 id);
int unsorted(const Quote *q);
void put_in(Quote *q, u32 list, int on);
void quote_go(const Quote *q);
/* Deleting, to the trash. A list goes alone: its quotes stay. */
void remove_quote(u32 id);
void remove_list(u32 id);
void erase_quote(u32 id); /* for good */
void erase_list(u32 id);
int trash_count(void);
void trash_empty(void);
void trash_expire(void); /* what has been there for too long */
extern int trash_days;   /* setting; 0 = never */

/* chooser.c: the panel beside the selection */
void chooser_add_view(void);
void chooser_open(void);
void chooser_closed(void);
void add_to_last(void);

/* page.c */
void page_add_view(void);
void page_closed(void);
void attribution(const Quote *q, char *out, size_t size, int markdown);
void one_line(char *out, size_t size, const char *s);

/* export.c */
void export_copy(const Quote *q);
void export_file(u32 list); /* 0 = all of them */

#endif
