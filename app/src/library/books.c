#include "library/books.h"

#include "library/collections.h"

#include "addons/extensions.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static Book **books;
static int count, cap;
static int *slots, nslots; /* hash table: index + 1, 0 = empty */
static ReadDay *days;
static int ndays, cdays;
static int dirty, writing, loaded;
static u32 version;
static ULONGLONG changed_at;

/* ---- time ---- */

u64 time_now(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000000;
}

int date_of(u64 t) {
    ULARGE_INTEGER u;
    FILETIME f;
    SYSTEMTIME s, l;
    u.QuadPart = t * 10000000 + 116444736000000000ull;
    f.dwLowDateTime = u.LowPart;
    f.dwHighDateTime = u.HighPart;
    if (!FileTimeToSystemTime(&f, &s) || !SystemTimeToTzSpecificLocalTime(NULL, &s, &l)) return 0;
    return l.wYear * 10000 + l.wMonth * 100 + l.wDay;
}

/* From noon, so that a change of hour never skips or repeats a day. */
int date_shift(int ago) {
    SYSTEMTIME l;
    FILETIME f;
    ULARGE_INTEGER u;
    GetLocalTime(&l);
    l.wHour = 12;
    SystemTimeToFileTime(&l, &f);
    u.LowPart = f.dwLowDateTime;
    u.HighPart = f.dwHighDateTime;
    u.QuadPart -= (ULONGLONG)ago * 864000000000ull;
    f.dwLowDateTime = u.LowPart;
    f.dwHighDateTime = u.HighPart;
    FileTimeToSystemTime(&f, &l);
    return l.wYear * 10000 + l.wMonth * 100 + l.wDay;
}

/* ---- index ---- */

static u64 path_hash(const wchar_t *path) {
    wchar_t low[1024];
    wcsncpy(low, path, 1023);
    low[1023] = 0;
    CharLowerW(low);
    return k_hash(low, wcslen(low) * sizeof(wchar_t), 0);
}

static void index_put(int i) {
    u64 h = path_hash(books[i]->path);
    int k = (int)(h % (u64)nslots);
    while (slots[k]) k = (k + 1) % nslots;
    slots[k] = i + 1;
}

static void reindex(void) {
    nslots = K_MAX(count * 3, 1024);
    k_free(slots);
    slots = k_alloc((size_t)nslots * sizeof(int));
    for (int i = 0; i < count; i++) index_put(i);
}

Book *book_find(const wchar_t *path) {
    if (!nslots) return NULL;
    for (int k = (int)(path_hash(path) % (u64)nslots); slots[k]; k = (k + 1) % nslots)
        if (!_wcsicmp(books[slots[k] - 1]->path, path)) return books[slots[k] - 1];
    return NULL;
}

Book *book_get(const wchar_t *path) {
    Book *b = book_find(path);
    if (b) return b;
    b = k_alloc(sizeof(*b));
    b->path = path_dup(path);
    b->added = time_now();
    K_PUSH(books, count, cap, b);
    if (count * 2 > nslots) reindex();
    else index_put(count - 1);
    books_changed();
    return b;
}

int books_count(void) { return count; }
Book *books_at(int i) { return books[i]; }
u64 book_stamp(const Book *b) { return b->size * 1000003u ^ b->modified; }

void book_set_path(Book *b, const wchar_t *path) {
    wchar_t *p = path_dup(path);
    Book *other = book_find(path);
    if (other && other != b) {
        /* only a blank record can be there; it steps aside */
        k_free(other->path);
        other->path = path_dup(L"");
    }
    RidaEvent e;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.type = RIDA_EVENT_DOCUMENT_MOVED;
    e.path = p;
    char *old = k_wide_to_utf8(b->path);
    e.text = old;
    k_free(b->path);
    b->path = p;
    reindex();
    books_changed();
    extensions_emit(&e); /* they may keep things by path as well */
    k_free(old);
}

/* Anything worth keeping? */
static int used(const Book *b) {
    return b->opened || b->favorite || b->title || b->author || b->series || b->tags || b->comment || b->nmarks || b->nhighlights || b->nin || b->trashed;
}

Book *book_appeared(const wchar_t *path, u64 size, u64 modified, int known_before) {
    Book *b = book_find(path);
    if (b) {
        if (b->size != size || b->modified != modified) {
            b->size = size;
            b->modified = modified;
            books_changed();
        }
        return b;
    }
    for (int i = 0; i < known_before && i < count; i++) {
        Book *o = books[i];
        if (o->size != size || o->modified != modified || !used(o)) continue;
        if (GetFileAttributesW(o->path) != INVALID_FILE_ATTRIBUTES) continue; /* a copy, not a move */
        app_log("library: a document moved, its history follows");
        book_set_path(o, path);
        return o;
    }
    b = book_get(path);
    /* the first time everything would be new: go by the date of the file */
    if (!known_before && modified / 10000000 > 11644473600ull) b->added = K_MIN(modified / 10000000 - 11644473600ull, b->added);
    b->size = size;
    b->modified = modified;
    return b;
}

/* ---- fields ---- */

void book_set(char **field, const char *v) {
    while (v && *v == ' ') v++;
    char *copy = v && *v ? k_strdup(v) : NULL;
    k_free(*field);
    *field = copy;
    books_changed();
}

/* Programs leave all kinds of rubbish as the title of what they export. */
static int sensible(const char *s) {
    static const char *const bad[] = {"microsoft word", "microsoft powerpoint", "untitled", "sin t", "document", "documento", "title", "slide 1"};
    static const char *const ends[] = {".doc", ".docx", ".pdf", ".indd", ".qxd", ".tex", ".dvi", ".tif", ".tiff", ".ps", ".fm", ".rtf", ".odt", ".xls", ".pmd"};
    int letters = 0;
    if (!s) return 0;
    for (int i = 0; i < K_COUNT(bad); i++)
        if (!k_strnicmp(s, bad[i], strlen(bad[i])) && (i < 2 || strlen(s) < strlen(bad[i]) + 6)) return 0;
    for (int i = 0; i < K_COUNT(ends); i++)
        if (k_ends_with_i(s, ends[i])) return 0;
    for (; *s; s++) letters += (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (u8)*s >= 0xC0;
    return letters >= 3;
}

void book_title(const Book *b, char *out, size_t size) {
    if (b->title) k_strlcpy(out, b->title, size);
    else if (sensible(b->file_title) && setting_num("file_titles", 1) != 0) k_strlcpy(out, b->file_title, size);
    else {
        char *u = k_wide_to_utf8(path_file_name(b->path)), *dot = strrchr(u, '.');
        if (dot && dot != u) *dot = 0;
        k_strlcpy(out, u, size);
        k_free(u);
    }
}

const char *book_author(const Book *b) { return b->author ? b->author : b->file_author ? b->file_author : ""; }
const char *book_series(const Book *b) { return b->series ? b->series : b->file_series ? b->file_series : ""; }

void book_add_time(Book *b, double seconds) {
    int today = date_shift(0);
    b->seconds += seconds;
    if (!ndays || days[ndays - 1].date != today) {
        ReadDay d = {today, 0};
        K_PUSH(days, ndays, cdays, d);
    }
    days[ndays - 1].seconds += seconds;
    books_changed();
}

int books_days(const ReadDay **d) {
    *d = days;
    return ndays;
}

/* ---- file ---- */

static void text(KBuf *b, const char *key, const char *v) {
    if (!v || !*v) return;
    k_buf_fmt(b, ", \"%s\": ", key);
    k_json_quote(b, v);
}
static void number(KBuf *b, const char *key, double v) {
    if (v != 0) k_buf_fmt(b, ", \"%s\": %.15g", key, v);
}
static void big(KBuf *b, const char *key, u64 v) {
    if (v) k_buf_fmt(b, ", \"%s\": \"%llu\"", key, (unsigned long long)v); /* does not fit a double */
}

static void write_book(KBuf *o, const Book *b) {
    char *p = k_wide_to_utf8(b->path);
    k_buf_str(o, "{\"path\": ");
    k_json_quote(o, p);
    k_free(p);
    big(o, "size", b->size), big(o, "modified", b->modified), number(o, "added", (double)b->added);
    number(o, "opened", (double)b->opened), number(o, "finished", (double)b->finished), number(o, "times", b->times);
    number(o, "seconds", b->seconds), number(o, "page", b->page), number(o, "pages", b->pages), number(o, "offset", (double)b->offset);
    number(o, "zoom", (double)b->zoom), number(o, "progress", (double)b->progress), number(o, "favorite", b->favorite);
    number(o, "trashed", (double)b->trashed), number(o, "deleted", b->deleted);
    if (b->nin) {
        k_buf_str(o, ", \"in\": [");
        for (int i = 0; i < b->nin; i++) k_buf_fmt(o, "%s%d", i ? "," : "", b->in[i]);
        k_buf_byte(o, ']');
    }
    text(o, "title", b->title), text(o, "author", b->author), text(o, "series", b->series), text(o, "tags", b->tags);
    text(o, "comment", b->comment), text(o, "sections", b->sections), big(o, "file", b->file_stamp), text(o, "file_title", b->file_title);
    text(o, "file_author", b->file_author), text(o, "file_series", b->file_series), text(o, "file_date", b->file_date);
    if (b->counts.stamp) {
        big(o, "counted", b->counts.stamp), number(o, "n_pages", b->counts.pages), number(o, "n_paragraphs", b->counts.paragraphs);
        number(o, "n_words", b->counts.words), number(o, "n_letters", b->counts.letters);
    }
    if (b->nstarts) {
        k_buf_str(o, ", \"starts\": [");
        for (int i = 0; i < b->nstarts; i++) k_buf_fmt(o, "%s%d", i ? "," : "", b->starts[i]);
        k_buf_byte(o, ']');
    }
    if (b->nmarks) {
        k_buf_str(o, ", \"marks\": [");
        for (int i = 0; i < b->nmarks; i++) {
            k_buf_fmt(o, "%s{\"page\": %d", i ? ", " : "", b->marks[i].page);
            number(o, "offset", (double)b->marks[i].offset), number(o, "time", (double)b->marks[i].time), text(o, "label", b->marks[i].label);
            k_buf_str(o, "}");
        }
        k_buf_str(o, "]");
    }
    if (b->nhighlights) {
        k_buf_str(o, ", \"highlights\": [");
        for (int i = 0; i < b->nhighlights; i++) {
            const Highlight *h = &b->highlights[i];
            k_buf_fmt(o, "%s{\"at\": [%d, %d, %d, %d]", i ? ", " : "", h->page_a, h->a, h->page_b, h->b);
            number(o, "color", h->color), number(o, "time", (double)h->time), text(o, "text", h->text), text(o, "note", h->note);
            k_buf_str(o, "}");
        }
        k_buf_str(o, "]");
    }
    k_buf_str(o, "}");
}

static void serialize(KBuf *o) {
    int n = 0;
    k_buf_str(o, "{\"schema\": 1,\n\"days\": [");
    for (int i = 0; i < ndays; i++) k_buf_fmt(o, "%s[%d, %.0f]", i ? ", " : "", days[i].date, days[i].seconds);
    k_buf_str(o, "],\n");
    collections_write(o);
    k_buf_str(o, "\"books\": [");
    for (int i = 0; i < count; i++) {
        if (!books[i]->path[0]) continue;
        k_buf_str(o, n++ ? ",\n" : "\n");
        write_book(o, books[i]);
    }
    k_buf_str(o, "\n]}\n");
}

static wchar_t *file(void) { return path_join(path_data_dir(), L"books.json"); }

static void write_work(void *arg) {
    KBuf *b = arg;
    wchar_t *p = file();
    if (!k_file_save(p, b->data, b->len)) app_log("books.json could not be written");
    k_free(p);
}
static void write_done(void *arg) {
    KBuf *b = arg;
    k_buf_free(b);
    k_free(b);
    writing = 0;
}

void books_changed(void) {
    if (!dirty) changed_at = GetTickCount64();
    dirty = 1;
    version++;
}
u32 books_version(void) { return version; }

void books_save_later(void) {
    if (!loaded || !dirty || writing || GetTickCount64() - changed_at < 4000) return;
    KBuf *b = k_alloc(sizeof(*b));
    serialize(b);
    dirty = 0;
    writing = 1; /* one at a time, so that an old one cannot land last */
    job_run(JOB_SOON, write_work, write_done, b);
}

void books_save(void) {
    KBuf b = {0};
    if (!loaded || (!dirty && !writing)) return;
    serialize(&b);
    write_work(&b);
    k_buf_free(&b);
    dirty = 0;
}

static char *get_text(const KJson *j, const char *key) {
    const char *s = k_json_str(j, key, NULL);
    return s && *s ? k_strdup(s) : NULL;
}
static u64 get_big(const KJson *j, const char *key) { return (u64)_strtoui64(k_json_str(j, key, "0"), NULL, 10); }

static void read_book(const KJson *j) {
    const char *path = k_json_str(j, "path", NULL);
    if (!path || !*path) return;
    wchar_t *w = k_utf8_to_wide(path);
    Book *b = book_get(w);
    k_free(w);
    b->size = get_big(j, "size"), b->modified = get_big(j, "modified");
    b->added = (u64)k_json_num(j, "added", 0), b->opened = (u64)k_json_num(j, "opened", 0), b->finished = (u64)k_json_num(j, "finished", 0);
    b->times = (int)k_json_num(j, "times", 0), b->seconds = k_json_num(j, "seconds", 0);
    b->page = (int)k_json_num(j, "page", 0), b->pages = (int)k_json_num(j, "pages", 0);
    b->offset = (float)k_json_num(j, "offset", 0), b->zoom = (float)k_json_num(j, "zoom", 0);
    b->progress = (float)k_json_num(j, "progress", 0), b->favorite = k_json_num(j, "favorite", 0) != 0;
    b->title = get_text(j, "title"), b->author = get_text(j, "author"), b->series = get_text(j, "series");
    b->tags = get_text(j, "tags"), b->comment = get_text(j, "comment"), b->sections = get_text(j, "sections"), b->file_stamp = get_big(j, "file");
    b->file_title = get_text(j, "file_title"), b->file_author = get_text(j, "file_author");
    b->file_series = get_text(j, "file_series"), b->file_date = get_text(j, "file_date");
    b->counts.stamp = get_big(j, "counted"), b->counts.pages = k_json_num(j, "n_pages", 0);
    b->counts.paragraphs = k_json_num(j, "n_paragraphs", 0), b->counts.words = k_json_num(j, "n_words", 0);
    b->counts.letters = k_json_num(j, "n_letters", 0);
    b->trashed = (u64)k_json_num(j, "trashed", 0), b->deleted = k_json_num(j, "deleted", 0) != 0;
    const KJson *l = k_json_get(j, "in");
    for (l = l ? l->child : NULL; l; l = l->next)
        if (l->type == K_JSON_NUMBER) K_PUSH(b->in, b->nin, b->cin, (int)l->num);
    l = k_json_get(j, "starts");
    int cstarts = 0;
    for (l = l ? l->child : NULL; l; l = l->next)
        if (l->type == K_JSON_NUMBER) K_PUSH(b->starts, b->nstarts, cstarts, (int)l->num);
    l = k_json_get(j, "marks");
    for (l = l ? l->child : NULL; l; l = l->next) {
        Bookmark m = {(int)k_json_num(l, "page", 0), (float)k_json_num(l, "offset", 0), (u64)k_json_num(l, "time", 0), get_text(l, "label")};
        K_PUSH(b->marks, b->nmarks, b->cmarks, m);
    }
    l = k_json_get(j, "highlights");
    for (l = l ? l->child : NULL; l; l = l->next) {
        Highlight h;
        memset(&h, 0, sizeof(h));
        const KJson *a = k_json_get(l, "at");
        int v[4] = {0, 0, 0, 0}, i = 0;
        for (a = a ? a->child : NULL; a && i < 4; a = a->next) v[i++] = (int)a->num;
        if (i < 4) continue;
        h.page_a = v[0], h.a = v[1], h.page_b = v[2], h.b = v[3];
        h.color = (int)k_json_num(l, "color", 0), h.time = (u64)k_json_num(l, "time", 0);
        h.text = get_text(l, "text"), h.note = get_text(l, "note");
        K_PUSH(b->highlights, b->nhighlights, b->chighlights, h);
    }
}

void books_load(void) {
    wchar_t *p = file();
    size_t n;
    u8 *d = k_file_load(p, &n);
    KArena a = {0};
    const KJson *j = d ? k_json_parse(&a, (char *)d, n) : NULL, *l = k_json_get(j, "books");
    if (d && !l) {
        /* never write over what could not be read: it may be recoverable */
        wchar_t name[64];
        swprintf(name, 64, L"books.damaged-%llu.json", (unsigned long long)time_now());
        wchar_t *keep = path_join(path_data_dir(), name);
        app_log("books.json is damaged; it was kept aside");
        MoveFileW(p, keep);
        k_free(keep);
    } else if (!d && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) {
        app_log("books.json exists but cannot be read; it will not be written");
        k_free(p);
        return; /* `loaded` stays 0: nothing will be saved over it */
    }
    for (l = l ? l->child : NULL; l; l = l->next) read_book(l);
    collections_read(k_json_get(j, "collections"));
    l = k_json_get(j, "days");
    for (l = l ? l->child : NULL; l; l = l->next)
        if (l->child && l->child->next) {
            ReadDay r = {(int)l->child->num, l->child->next->num};
            K_PUSH(days, ndays, cdays, r);
        }
    k_arena_free(&a);
    k_free(d);
    k_free(p);
    dirty = 0;
    loaded = 1;
}
