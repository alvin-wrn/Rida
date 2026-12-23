/* The documents found in the reader's folders. UI thread only. */
#ifndef APP_LIBRARY_H
#define APP_LIBRARY_H

#include "library/books.h"

typedef struct LibItem {
    wchar_t *path;
    char *name; /* without extension */
    char ext[16];
    u64 size, modified;
    Book *book;
    u64 key;                    /* identifies path + contents version */
} LibItem;

void library_init(void);
void library_rescan(void);
int library_scanning(void);
u32 library_generation(void); /* goes up when the items are replaced */
int library_count(void);
const LibItem *library_at(int i);

int library_folder_count(void);
const wchar_t *library_folder(int i);
void library_add_folder(const wchar_t *dir);
void library_remove_folder(int i);
/* Also watch the folder of the open document (NULL = none). */
void library_watch_document(const wchar_t *path);

#endif
