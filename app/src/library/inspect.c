#include "library/inspect.h"

#include "addons/formats.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "doc/pagetext.h"
#include "library/library.h"
#include "ui/ui.h"

#include <math.h>

/* ---- what files say of themselves ---- */

typedef struct Info {
    wchar_t *path;
    u64 stamp;
    int ok, pages;
    char title[300], author[200], series[200], date[64];
} Info;

static int running, next;
static volatile LONG stopping;

/* A file kept in the cloud would have to be downloaded just to know its title. */
static int remote(const wchar_t *path) {
    DWORD a = GetFileAttributesW(path);
    return a == INVALID_FILE_ATTRIBUTES || (a & (FILE_ATTRIBUTE_OFFLINE | 0x40000 /* recall on open */ | 0x400000 /* on data access */));
}

static void info_work(void *arg) {
    Info *i = arg;
    RidaLayout l;
    memset(&l, 0, sizeof(l));
    l.struct_size = sizeof(l);
    l.width = 640, l.height = 960, l.font_scale = 1;
    int status;
    if (stopping || remote(i->path)) return;
    Document *d = document_open(i->path, NULL, &l, &status);
    i->ok = 1; /* also when it cannot be opened: it is not worth trying again */
    if (!d) return;
    i->pages = d->f->page_count(d->d);
    if (d->f->metadata) {
        d->f->metadata(d->d, "title", i->title, sizeof(i->title));
        d->f->metadata(d->d, "author", i->author, sizeof(i->author));
        d->f->metadata(d->d, "series", i->series, sizeof(i->series));
        d->f->metadata(d->d, "date", i->date, sizeof(i->date));
    }
    document_unref(d);
}

static void info_done(void *arg) {
    Info *i = arg;
    Book *b = book_find(i->path);
    running--;
    if (b && i->ok && book_stamp(b) == i->stamp) {
        b->file_stamp = i->stamp;
        book_set(&b->file_title, i->title);
        book_set(&b->file_author, i->author);
        book_set(&b->file_series, i->series);
        book_set(&b->file_date, i->date);
        if (i->pages) b->pages = i->pages;
    }
    k_free(i->path);
    k_free(i);
}

void inspect_restart(void) { next = 0; }

void inspect_step(void) {
    while (running < 2 && next < library_count()) {
        const LibItem *it = library_at(next++);
        if (!it->book || it->book->file_stamp == book_stamp(it->book)) continue;
        Info *i = k_alloc(sizeof(*i));
        i->path = path_dup(it->path);
        i->stamp = book_stamp(it->book);
        running++;
        job_run(JOB_LATER, info_work, info_done, i);
    }
}

/* ---- counting ---- */

typedef struct Count {
    wchar_t *path;
    u64 stamp;
    BookCounts c;
    int ok;
} Count;

static u64 counting; /* stamp of the one under way */
static volatile LONG progress;

static int is_space(u32 c) { return c <= ' ' || c == 0xA0 || (c >= 0x2000 && c <= 0x200B) || c == 0x3000; }
static int is_letter(u32 c) {
    return (c | 32) - 'a' < 26 || (c >= 0xC0 && c < 0x2000 && c != 0xD7 && c != 0xF7) || (c >= 0x2C00 && c < 0x2E00) || (c >= 0x3040 && c < 0xFB00) ||
           (c >= 0x20000 && c < 0x30000);
}
/* Scripts written without spaces: each character counts as a word. */
static int is_ideograph(u32 c) { return (c >= 0x3040 && c < 0xA000) || (c >= 0x20000 && c < 0x30000); }

static void count_page(const PageText *t, BookCounts *c) {
    int in_word = 0, line = 0; /* line: something on this line already */
    float left = 1e9f, right = 0;
    for (int i = 0; i < t->n; i++) left = K_MIN(left, t->runs[i].x), right = K_MAX(right, t->runs[i].x + t->runs[i].w);
    float last_y = -1e9f, last_h = 0, last_end = 0;
    for (int i = 0; i < t->n; i++) {
        const TextRun *r = &t->runs[i];
        const char *s = r->s;
        int solid = 0;
        while (*s) solid |= !is_space(k_utf8_next(&s, NULL));
        if (!line && solid) {
            /* a paragraph starts after a gap, an indent, or a line cut short */
            float gap = r->y - last_y - last_h, h = K_MAX(r->h, 1);
            if (last_h <= 0 || gap > h * 0.75f || gap < -h || last_end < right - (right - left) * 0.18f ||
                (r->x > left + h * 0.8f && r->x < left + h * 4))
                c->paragraphs++;
            line = 1;
        }
        for (s = r->s; *s;) {
            u32 ch = k_utf8_next(&s, NULL);
            int letter = is_letter(ch), digit = ch >= '0' && ch <= '9';
            c->letters += letter;
            if (is_ideograph(ch)) c->words++, in_word = 0;
            else if (letter || digit) c->words += !in_word, in_word = 1;
            else if (ch != '\'' && ch != 0x2019 && ch != '-' && ch != 0xAD) in_word = 0;
        }
        size_t n = strlen(r->s);
        int broken = r->line_end && n > 1 && r->s[n - 1] == '-'; /* the word goes on below */
        if (r->line_end ? !broken : i + 1 < t->n && t->runs[i + 1].x > r->x + r->w + r->h * 0.12f) in_word = 0;
        if (solid) last_y = r->y, last_h = r->h, last_end = r->x + r->w;
        if (r->line_end) line = 0;
    }
}

static void count_work(void *arg) {
    Count *q = arg;
    RidaLayout l;
    memset(&l, 0, sizeof(l));
    l.struct_size = sizeof(l);
    l.width = 640, l.height = 960, l.font_scale = 1;
    int status;
    Document *d = document_open(q->path, NULL, &l, &status);
    if (!d) return;
    int n = d->f->page_count(d->d);
    q->c.pages = n;
    for (int i = 0; i < n && !stopping; i++) {
        PageText *t = pagetext_load(d, i, 0);
        count_page(t, &q->c);
        pagetext_free(t);
        InterlockedExchange(&progress, (LONG)((i + 1) * 100.0 / n));
    }
    q->ok = !stopping;
    document_unref(d);
}

static void count_done(void *arg) {
    Count *q = arg;
    Book *b = book_find(q->path);
    counting = 0;
    if (b && book_stamp(b) == q->stamp) {
        b->counts = q->c;
        b->counts.stamp = q->stamp; /* also after an error: nothing to gain by insisting */
        books_changed();
    }
    k_free(q->path);
    k_free(q);
    ui_redraw();
}

void inspect_count(Book *b) {
    u64 stamp = book_stamp(b);
    if (counting || b->counts.stamp == stamp || !b->size) return;
    counting = stamp;
    InterlockedExchange(&progress, 0);
    Count *q = k_alloc(sizeof(*q));
    q->path = path_dup(b->path);
    q->stamp = stamp;
    job_run(JOB_LATER, count_work, count_done, q);
}

int inspect_counting(const Book *b) { return counting && counting == book_stamp(b); }
int inspect_progress(void) { return (int)progress; }
void inspect_stop(void) { InterlockedExchange(&stopping, 1); }
