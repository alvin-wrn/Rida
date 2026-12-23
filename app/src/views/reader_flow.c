/*
 * Fixed pages that are not so fixed: a Word document is shared out in pages by
 * us, so another font changes what is on each. Marks and the reading position
 * are kept by page. To move them along, the book remembers how many characters
 * come before each page; when that changes, everything finds its characters.
 */
#include "core/jobs.h"
#include "ai/talk.h"
#include "views/reader_state.h"

#include <math.h>

typedef struct Flow {
    Document *d;
    LONG epoch;
    int *starts, n; /* n pages, n + 1 entries */
    int page;       /* where the reader was, in the previous layout */
    float part;
    float shown;    /* page and part that were put on screen */
} Flow;

static u32 known_serial; /* document and layout that the counts are of */
static LONG known_epoch;

const int *reader_flow_starts(int *n) {
    const Book *b = rd.book;
    if (!rd.doc || !b || !b->starts || known_serial != rd.serial || known_epoch != rd.doc->epoch) return NULL;
    *n = b->nstarts - 1;
    return b->starts;
}

static void work(void *arg) {
    Flow *f = arg;
    f->n = document_pages(f->d);
    f->starts = k_alloc((size_t)(f->n + 1) * sizeof(int));
    for (int i = 0; i < f->n && f->epoch == f->d->epoch; i++) {
        PageText *t = pagetext_load(f->d, i, 0);
        TextPos end = {i, t->n, 0};
        f->starts[i + 1] = f->starts[i] + pagetext_index(t, end);
        pagetext_free(t);
    }
}

static int page_of(const int *starts, int n, int at) {
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (starts[mid] <= at) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

static void move_place(const Book *b, const Flow *f, int *page, float *part) {
    int p = K_CLAMP(*page, 0, b->nstarts - 2);
    int at = b->starts[p] + (int)(*part * (float)(b->starts[p + 1] - b->starts[p])), q = page_of(f->starts, f->n, at);
    *part = K_CLAMP((float)(at - f->starts[q]) / (float)K_MAX(f->starts[q + 1] - f->starts[q], 1), 0, 1);
    *page = q;
}

static void move_end(const Book *b, const Flow *f, int *page, int *index, int end) {
    int at = b->starts[K_CLAMP(*page, 0, b->nstarts - 2)] + *index - end;
    *page = page_of(f->starts, f->n, at);
    *index = at - f->starts[*page] + end;
}

static void move_marks(Book *b, const Flow *f) {
    for (int i = 0; i < b->nmarks; i++) {
        float top = b->marks[i].offset;
        move_place(b, f, &b->marks[i].page, &top);
        b->marks[i].offset = 0; /* fixed pages are marked whole */
    }
    for (int i = 0; i < b->nhighlights; i++) {
        Highlight *h = &b->highlights[i];
        move_end(b, f, &h->page_a, &h->a, 0);
        move_end(b, f, &h->page_b, &h->b, 1);
        h->seen_a = h->seen_b = 0;
    }
    for (int i = 0; i < talk_count(); i++) { /* regions have an anchor, which goes along by itself */
        Talk *t = talk_at(i);
        move_end(b, f, &t->page_a, &t->a, 0);
        move_end(b, f, &t->page_b, &t->b, 1);
        t->spot.seen_a = t->spot.seen_b = 0;
    }
    if (talk_count()) talk_changed();
}

static void done(void *arg) {
    Flow *f = arg;
    Book *b = rd.book;
    if (f->d == rd.doc && b && f->epoch == rd.doc->epoch && f->n > 0) {
        /* with another number of characters it is another text: nothing to follow */
        int same_text = b->starts && b->nstarts > 1 && b->starts[b->nstarts - 1] == f->starts[f->n];
        int changed = !b->starts || b->nstarts != f->n + 1 || memcmp(b->starts, f->starts, (size_t)b->nstarts * sizeof(int));
        int page = f->page;
        reader_anchor_save();
        /* they did not go elsewhere meanwhile */
        int still = fabsf((float)rd.anchor_page + rd.anchor_offset - f->shown) < 0.9f;
        if (same_text && changed) {
            move_marks(b, f);
            move_place(b, f, &f->page, &f->part);
        }
        if (changed) {
            k_free(b->starts);
            b->starts = f->starts;
            b->nstarts = f->n + 1;
            f->starts = NULL;
            books_changed();
        }
        known_serial = rd.serial;
        known_epoch = f->epoch;
        reader_sizes_from_plugin(); /* now it is the real number of pages */
        reader_measure();
        reader_anchor_restore();
        if (still && (f->page != page || page != rd.page)) reader_go_part(f->page, f->part);
        ui_redraw();
    }
    k_free(f->starts);
    document_unref(f->d);
    k_free(f);
}

void reader_flow_check(int page, float part) {
    if (rd.reflow || !rd.doc->f->set_layout) return;
    Flow *f = k_alloc(sizeof(*f));
    document_ref(rd.doc);
    f->d = rd.doc;
    f->epoch = rd.doc->epoch;
    f->page = page;
    f->part = part;
    f->shown = (float)K_MIN(page, rd.n - 1) + part;
    job_run(JOB_SOON, work, done, f);
}
