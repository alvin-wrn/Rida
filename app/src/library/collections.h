/*
 * Collections: lists of documents with a name chosen by the reader. A document
 * can be in several. They are kept in books.json, with the documents.
 */
#ifndef APP_COLLECTIONS_H
#define APP_COLLECTIONS_H

#include "kit/io.h"
#include "library/books.h"

typedef struct Collection { int id; char *name; } Collection;

int collections_count(void); /* by name */
const Collection *collections_at(int i);
const Collection *collection_find(int id);
/* The one with that name, made if there is none. */
int collection_named(const char *name);
/* 0 if another one has that name. */
int collection_rename(int id, const char *name);
void collection_remove(int id); /* its documents stay in the library */

int book_in(const Book *b, int id);
void book_put(Book *b, int id, int on);

void collections_write(KBuf *b);
void collections_read(const KJson *list);

#endif
