#include "library/shelf.h"

#include "addons/formats.h"
#include "library/collections.h"

#include "core/paths.h"
#include "library/roots.h"

#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DAY 86400u

/* ---- searching text ---- */

/* Letters with accents become the plain one, as people type them. */
static u32 fold(u32 c) {
    static const char latin[] = "aaaaaaaceeeeiiiidnooooo*ouuuuy*saaaaaaaceeeeiiiidnooooo/ouuuuy*y"; /* U+00C0.. */
    static const char ext[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzz"; /* U+0100.. */
    if (c < 128) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c >= 0xC0 && c < 0x100) return (u32)latin[c - 0xC0] == '*' ? c : (u32)latin[c - 0xC0];
    if (c >= 0x100 && c < 0x100 + sizeof(ext) - 1) return (u32)ext[c - 0x100];
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x391 && c <= 0x3A9) return c + 32;
    return c;
}

int text_contains(const char *s, const char *what) {
    for (;; k_utf8_next(&s, NULL)) {
        const char *a = s, *b = what;
        while (*b && *a) {
            const char *x = a, *y = b;
            if (fold(k_utf8_next(&x, NULL)) != fold(k_utf8_next(&y, NULL))) break;
            a = x, b = y;
        }
        if (!*b) return 1;
        if (!*s) return 0;
    }
}

int text_order(const char *a, const char *b) {
    wchar_t *p = k_utf8_to_wide(a), *q = k_utf8_to_wide(b);
    int c = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, p, -1, q, -1, NULL, NULL, 0);
    k_free(p);
    k_free(q);
    return c ? c - 2 : 0;
}

/* Every word has to be somewhere: title, author, series, tags or file name. */
static int matches(const LibItem *it, const char *query) {
    char title[300], word[128];
    const Book *b = it->book;
    book_title(b, title, sizeof(title));
    for (const char *p = query; *p;) {
        size_t n = 0;
        while (*p == ' ') p++;
        while (*p && *p != ' ') {
            if (n < sizeof(word) - 1) word[n++] = *p;
            p++;
        }
        word[n] = 0;
        if (n && !text_contains(title, word) && !text_contains(book_author(b), word) && !text_contains(book_series(b), word) &&
            !text_contains(it->name, word) && !(b->tags && text_contains(b->tags, word)) && k_stricmp(it->ext, word))
            return 0;
    }
    return 1;
}

/* ---- documents outside the library folders ---- */

static LibItem **extra;
static int nextra, cextra;

const LibItem *shelf_item(Book *b) {
    for (int i = 0; i < library_count(); i++)
        if (library_at(i)->book == b) return library_at(i);
    LibItem *it = NULL;
    for (int i = 0; i < nextra; i++)
        if (extra[i]->book == b) it = extra[i];
    if (!it) {
        it = k_alloc(sizeof(*it));
        it->book = b;
        K_PUSH(extra, nextra, cextra, it);
    }
    if (!it->path || wcscmp(it->path, b->path) || it->size != b->size || it->modified != b->modified) {
        k_free(it->path);
        k_free(it->name);
        it->path = path_dup(b->path);
        it->name = k_wide_to_utf8(path_file_name(b->path));
        char *dot = strrchr(it->name, '.');
        if (dot && dot != it->name) *dot = 0;
        path_extension(b->path, it->ext, sizeof(it->ext));
        it->size = b->size;
        it->modified = b->modified;
        it->key = k_hash(it->path, wcslen(it->path) * sizeof(wchar_t), it->size ^ it->modified);
    }
    return it;
}

/* ---- sections ---- */

int book_on_shelf(const Book *b, int s, u64 now) {
    int started = b->opened && b->progress > 0;
    if (s >= SHELF_COLLECTION) return book_in(b, s - SHELF_COLLECTION);
    switch (s) {
    case SHELF_READING: return started && !b->finished;
    case SHELF_FAVORITES: return b->favorite;
    case SHELF_MOST_READ: return b->seconds >= 60;
    case SHELF_NEW: return b->added + 30 * DAY > now;
    case SHELF_UNREAD: return !b->opened && !b->finished;
    case SHELF_FORGOTTEN: return started && !b->finished && b->opened + 30 * DAY < now;
    case SHELF_FINISHED: return b->finished != 0;
    default: return 1;
    }
}

static int ordering;
static ShelfSort sorting;
static int backwards;

int shelf_has_order(int s) { return s < SHELF_COLLECTION && s != SHELF_ALL && s != SHELF_FAVORITES && s != SHELF_UNREAD; }

/* Names start by A; dates by the newest and sizes by the largest. */
int sort_ascending(ShelfSort sort, int reversed) { return (sort == SORT_TITLE || sort == SORT_AUTHOR || sort == SORT_TYPE || sort == SORT_SERIES) != !!reversed; }

int item_pages(const LibItem *it) {
    const RidaFormat *f = it->book->pages > 0 ? format_for(it->ext) : NULL;
    return f && !(f->flags & RIDA_FORMAT_REFLOW) ? it->book->pages : 0;
}

float book_done(const Book *b) { return b->finished ? 1 : b->opened ? K_CLAMP(b->progress, 0, 1) : 0; }

static int down(u64 a, u64 b) { return (a < b) - (a > b); }

static int compare(const void *x, const void *y) {
    const LibItem *p = *(const LibItem *const *)x, *q = *(const LibItem *const *)y;
    const Book *a = p->book, *b = q->book;
    char s[300], t[300];
    int c = 0;
    if (sorting == SORT_OWN) {
        switch (ordering) {
        case SHELF_TRASH: c = down(a->trashed, b->trashed); break;
        case SHELF_READING: c = down(a->opened, b->opened); break;
        case SHELF_MOST_READ: c = (a->seconds < b->seconds) - (a->seconds > b->seconds); break;
        case SHELF_NEW: c = down(a->added, b->added); break;
        case SHELF_FORGOTTEN: c = down(b->opened, a->opened); break; /* the longest forgotten first */
        case SHELF_FINISHED: c = down(a->finished, b->finished); break;
        }
    } else {
        /* those without a date, an author or pages go last, whatever the direction */
        const char *m = "", *n = "";
        int none = 0, pages_a, pages_b;
        switch (sorting) {
        case SORT_RECENT: none = !a->opened - !b->opened, c = down(a->opened, b->opened); break;
        case SORT_ADDED: c = down(a->added, b->added); break;
        case SORT_SIZE: c = down(a->size, b->size); break;
        case SORT_AUTHOR: m = book_author(a), n = book_author(b); break;
        case SORT_SERIES: m = book_series(a), n = book_series(b); break;
        case SORT_TYPE:
            format_label(p->ext, s, sizeof(s)), format_label(q->ext, t, sizeof(t));
            m = s, n = t;
            break;
        case SORT_PROGRESS: c = (book_done(a) < book_done(b)) - (book_done(a) > book_done(b)); break;
        case SORT_PAGES:
            pages_a = item_pages(p), pages_b = item_pages(q);
            none = !pages_a - !pages_b, c = down((u64)pages_a, (u64)pages_b);
            break;
        case SORT_TIME: c = (a->seconds < b->seconds) - (a->seconds > b->seconds); break;
        default: break;
        }
        if (*m || *n) none = !*m - !*n, c = text_order(m, n);
        if (none) return none;
        if (backwards) c = -c;
    }
    if (c) return c;
    book_title(a, s, sizeof(s));
    book_title(b, t, sizeof(t));
    c = text_order(s, t);
    if (backwards && sorting == SORT_TITLE) c = -c;
    return c ? c : wcscmp(p->path, q->path);
}
/* Every document: those in the folders, and those opened from elsewhere. */
static const LibItem **all, **bin; /* bin: in the trash */
static int nall, call, nbin, cbin;
static int counts[SHELVES], tagged;
static u32 seen_library, seen_books;

static void refresh(void) {
    if (seen_books && seen_library == library_generation() && seen_books == books_version()) return;
    seen_library = library_generation();
    seen_books = books_version();
    u64 now = time_now();
    nall = nbin = 0;
    for (int i = 0; i < library_count(); i++) {
        const Book *b = library_at(i)->book;
        if (!b->trashed && !b->deleted && !roots_excluded(library_at(i)->path)) K_PUSH(all, nall, call, library_at(i));
    }
    for (int i = 0; i < books_count(); i++) {
        Book *b = books_at(i);
        if (b->trashed && b->path[0]) K_PUSH(bin, nbin, cbin, shelf_item(b));
        /* missing from its folder means deleted */
        if (b->opened && !b->missing && !b->trashed && !b->deleted && b->path[0] && !roots_included(b->path) && !roots_excluded(b->path)) K_PUSH(all, nall, call, shelf_item(b));
    }
    memset(counts, 0, sizeof(counts));
    tagged = 0;
    for (int i = 0; i < nall; i++) {
        for (int s = 0; s < SHELVES; s++) counts[s] += book_on_shelf(all[i]->book, s, now);
        tagged |= all[i]->book->tags != NULL;
    }
}

int shelf_count(int s) {
    refresh();
    if (s == SHELF_TRASH) return nbin;
    if (s < SHELVES) return counts[s];
    int n = 0;
    for (int i = 0; i < nall; i++) n += book_in(all[i]->book, s - SHELF_COLLECTION);
    return n;
}

static const LibItem *of_section(int s, int i, u64 now) {
    const LibItem *it = (s == SHELF_TRASH ? bin : all)[i];
    return s == SHELF_TRASH || book_on_shelf(it->book, s, now) ? it : NULL;
}

static void name_add(ShelfName *v, int *n, int max, const char *name) {
    int k = 0;
    while (k < *n && k_stricmp(v[k].name, name)) k++;
    if (k == *n && k < max) k_strlcpy(v[(*n)++].name, name, sizeof(v[0].name));
}

static int by_name(const void *a, const void *b) { return text_order(((const ShelfName *)a)->name, ((const ShelfName *)b)->name); }

int shelf_types(int s, ShelfName *v, int max) {
    refresh();
    int n = 0;
    u64 now = time_now();
    for (int i = 0; i < (s == SHELF_TRASH ? nbin : nall); i++) {
        const LibItem *it = of_section(s, i, now);
        char name[64] = "";
        if (it) format_label(it->ext, name, sizeof(name));
        if (*name) name_add(v, &n, max, name);
    }
    qsort(v, (size_t)n, sizeof(*v), by_name);
    return n;
}

/* The next one of a list with commas; 0 at the end. */
static int next_tag(const char **p, char *out, size_t size) {
    while (**p) {
        const char *a = *p + strspn(*p, " ,"), *b = a + strcspn(a, ",");
        *p = b;
        while (b > a && b[-1] == ' ') b--;
        if (b == a) continue;
        k_strlcpy(out, a, K_MIN(size, (size_t)(b - a) + 1));
        return 1;
    }
    return 0;
}

int shelf_tags(int s, ShelfName *v, int max) {
    refresh();
    int n = 0;
    u64 now = time_now();
    char tag[64];
    for (int i = 0; i < (s == SHELF_TRASH ? nbin : nall); i++) {
        const LibItem *it = of_section(s, i, now);
        const char *p = it && it->book->tags ? it->book->tags : "";
        while (next_tag(&p, tag, sizeof(tag))) name_add(v, &n, max, tag);
    }
    qsort(v, (size_t)n, sizeof(*v), by_name);
    return n;
}

int shelf_tagged(void) {
    refresh();
    return tagged;
}

static int passes(const LibItem *it, const ShelfFilter *f) {
    const Book *b = it->book;
    char name[64];
    if (f->favorite && !b->favorite) return 0;
    if (f->state == STATE_UNREAD && (b->opened || b->finished)) return 0;
    if (f->state == STATE_READING && (!b->opened || b->finished)) return 0;
    if (f->state == STATE_FINISHED && !b->finished) return 0;
    if (f->in > 0 && !book_in(b, f->in)) return 0;
    if (f->in == IN_NONE)
        for (int i = 0; i < b->nin; i++)
            if (collection_find(b->in[i])) return 0;
    if (f->type[0]) {
        format_label(it->ext, name, sizeof(name));
        if (strcmp(name, f->type)) return 0;
    }
    if (f->tag[0]) {
        const char *p = b->tags ? b->tags : "";
        int has = 0;
        while (!has && next_tag(&p, name, sizeof(name))) has = !k_stricmp(name, f->tag);
        if (!has) return 0;
    }
    return !f->query[0] || matches(it, f->query);
}

static const ShelfFilter nothing;

int shelf_count_with(int s, const ShelfFilter *f) {
    refresh();
    int n = 0;
    u64 now = time_now();
    for (int i = 0; i < (s == SHELF_TRASH ? nbin : nall); i++) {
        const LibItem *it = of_section(s, i, now);
        n += it && passes(it, f ? f : &nothing);
    }
    return n;
}

int shelf_list(int s, ShelfSort sort, int reversed, const ShelfFilter *f, const LibItem *const **v) {
    static const LibItem **list;
    static int n, cap;
    static ShelfFilter last;
    static int last_shelf = SHELVES;
    static ShelfSort last_sort;
    static int last_reversed;
    static u32 lib, books;
    if (!f) f = &nothing;
    refresh();
    if (last_shelf != s || last_sort != sort || last_reversed != reversed || memcmp(&last, f, sizeof(last)) || lib != seen_library || books != seen_books) {
        u64 now = time_now();
        n = 0;
        for (int i = 0; i < (s == SHELF_TRASH ? nbin : nall); i++) {
            const LibItem *it = of_section(s, i, now);
            if (it && passes(it, f)) K_PUSH(list, n, cap, it);
        }
        ordering = s;
        sorting = sort;
        backwards = reversed;
        if (n) qsort(list, (size_t)n, sizeof(*list), compare);
        last_shelf = s, last_sort = sort, last_reversed = reversed, lib = seen_library, books = seen_books;
        last = *f;
    }
    *v = list;
    return n;
}
