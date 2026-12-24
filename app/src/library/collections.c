#include "library/collections.h"

#include "library/shelf.h"

#include <stdlib.h>

static Collection *list;
static int count, cap, next = 1;

int collections_count(void) { return count; }
const Collection *collections_at(int i) { return &list[i]; }

const Collection *collection_find(int id) {
    for (int i = 0; i < count; i++)
        if (list[i].id == id) return &list[i];
    return NULL;
}

static int by_name(const void *a, const void *b) { return text_order(((const Collection *)a)->name, ((const Collection *)b)->name); }

static void add(int id, const char *name) {
    Collection c = {id, k_strdup(name)};
    K_PUSH(list, count, cap, c);
    qsort(list, (size_t)count, sizeof(*list), by_name);
    next = K_MAX(next, id + 1);
}

static int named(const char *name) {
    for (int i = 0; i < count; i++)
        if (!k_stricmp(list[i].name, name)) return list[i].id;
    return 0;
}

int collection_named(const char *name) {
    int id = named(name);
    if (id) return id;
    id = next;
    add(id, name);
    books_changed();
    return id;
}

int collection_rename(int id, const char *name) {
    int other = named(name);
    if (other && other != id) return 0;
    for (int i = 0; i < count; i++) {
        if (list[i].id != id) continue;
        char *s = k_strdup(name);
        k_free(list[i].name);
        list[i].name = s;
        qsort(list, (size_t)count, sizeof(*list), by_name);
        books_changed();
        return 1;
    }
    return 0;
}

void collection_remove(int id) {
    for (int i = 0; i < books_count(); i++) book_put(books_at(i), id, 0);
    for (int i = 0; i < count; i++) {
        if (list[i].id != id) continue;
        k_free(list[i].name);
        memmove(&list[i], &list[i + 1], (size_t)(--count - i) * sizeof(*list));
        break;
    }
    books_changed();
}

int book_in(const Book *b, int id) {
    for (int i = 0; i < b->nin; i++)
        if (b->in[i] == id) return 1;
    return 0;
}

void book_put(Book *b, int id, int on) {
    if (book_in(b, id) == !!on) return;
    if (on) {
        K_PUSH(b->in, b->nin, b->cin, id);
    } else {
        int n = 0;
        for (int i = 0; i < b->nin; i++)
            if (b->in[i] != id) b->in[n++] = b->in[i];
        b->nin = n;
    }
    books_changed();
}

void collections_write(KBuf *b) {
    k_buf_str(b, "\"collections\": [");
    for (int i = 0; i < count; i++) {
        k_buf_fmt(b, "%s{\"id\": %d, \"name\": ", i ? ", " : "", list[i].id);
        k_json_quote(b, list[i].name);
        k_buf_str(b, "}");
    }
    k_buf_str(b, "],\n");
}

void collections_read(const KJson *l) {
    for (l = l ? l->child : NULL; l; l = l->next) {
        int id = (int)k_json_num(l, "id", 0);
        const char *name = k_json_str(l, "name", "");
        if (id > 0 && *name && !collection_find(id)) add(id, name);
    }
}
