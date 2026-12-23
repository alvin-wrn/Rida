/* Searches a document on a worker, page by page, showing hits as they come. */
#include "core/jobs.h"
#include "doc/pagetext.h"

#include <stdlib.h>

#define MAX_MATCHES 5000

typedef struct Search {
    volatile long cancel;
    Document *d;
    LONG epoch;
    char *needle; /* folded */
    int from;
} Search;

typedef struct Batch {
    Search *s;
    Match *m;
    int n, cap;
    int last, letters;
} Batch;

static Search *current;
static Match *matches;
static int nmatches, cmatches, hits, letters, finished;

/* Folds case and the accents of Latin letters, so "avion" finds "Avión". */
static u32 fold(u32 c) {
    static const char latin[] = "aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypy"; /* U+00C0.. */
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0xC0 && c <= 0xFF) return c == 0xD7 || c == 0xF7 ? c : (u32)latin[c - 0xC0];
    if (c >= 0x391 && c <= 0x3A9) return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if (c >= 0x100 && c <= 0x17F) {
        static const char ext[] = /* one letter per code point */
            "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
            "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
        return (u32)ext[c - 0x100];
    }
    if (c == 0x2019 || c == 0x2018) return '\'';
    if (c == 0x201C || c == 0x201D) return '"';
    if (c == 0xA0 || c == '\t' || c == '\n') return ' ';
    return c;
}

typedef struct Unit { u32 c; int run, ch; } Unit;

static void find_in(const PageText *t, const u32 *needle, int nn, Batch *out) {
    Unit *u = NULL;
    int n = 0, cap = 0;
    for (int i = 0; i < t->n; i++) {
        const TextRun *r = &t->runs[i];
        const char *s = r->s;
        for (int k = 0; *s; k++) {
            Unit x = {fold(k_utf8_next(&s, NULL)), i, k};
            if (x.c == 0xAD || (x.c == ' ' && n && u[n - 1].c == ' ')) continue;
            K_PUSH(u, n, cap, x);
        }
        int gap = i + 1 < t->n && t->runs[i + 1].x > r->x + r->w + r->h * 0.12f;
        if ((r->line_end || gap) && n && u[n - 1].c != ' ') {
            /* a word cut at the end of a line is one word */
            if (r->line_end && u[n - 1].c == '-' && n > 1 && u[n - 2].c > 'A') {
                n--;
            } else {
                Unit x = {' ', i, r->chars};
                K_PUSH(u, n, cap, x);
            }
        }
    }
    out->letters += n;
    for (int i = 0; i + nn <= n; i++) {
        int k = 0;
        while (k < nn && u[i + k].c == needle[k]) k++;
        if (k < nn) continue;
        for (int a = i; a < i + nn;) { /* one rectangle per run it spans */
            int b = a;
            while (b < i + nn && u[b].run == u[a].run) b++;
            Match m = {t->page, a == i, pagetext_rect(&t->runs[u[a].run], u[a].ch, u[b - 1].ch + 1)};
            K_PUSH(out->m, out->n, out->cap, m);
            a = b;
        }
        i += nn - 1;
    }
    k_free(u);
}

static int by_page(const void *a, const void *b) {
    const Match *x = a, *y = b;
    if (x->page != y->page) return x->page - y->page;
    return x->group - y->group;
}

static void deliver(void *arg) {
    Batch *b = arg;
    if (b->s == current) {
        letters += b->letters;
        /* matches arrive with group = "starts a hit": number them, then keep
         * the list in page order although the search began in the middle */
        for (int i = 0; i < b->n && nmatches < MAX_MATCHES; i++) {
            Match m = b->m[i];
            if (m.group) hits++;
            m.group = hits;
            K_PUSH(matches, nmatches, cmatches, m);
        }
        qsort(matches, (size_t)nmatches, sizeof(Match), by_page);
        int g = 0, prev = -1;
        for (int i = 0; i < nmatches; i++) {
            if (matches[i].group != prev) g++, prev = matches[i].group;
            matches[i].group = g;
        }
        if (nmatches >= MAX_MATCHES) InterlockedExchange(&b->s->cancel, 1);
    }
    if (b->last) {
        if (b->s == current) current = NULL, finished = 1;
        document_unref(b->s->d);
        k_free(b->s->needle);
        k_free(b->s);
    }
    k_free(b->m);
    k_free(b);
}

static void work(void *arg) {
    Search *s = arg;
    int n = s->d->f->page_count(s->d->d), nn = 0;
    u32 needle[256];
    for (const char *p = s->needle; *p && nn < 256;) needle[nn++] = fold(k_utf8_next(&p, NULL));
    Batch *b = k_alloc(sizeof(*b));
    b->s = s;
    ULONGLONG sent = GetTickCount64();
    for (int i = 0; i < n && nn && !s->cancel && s->epoch == s->d->epoch; i++) {
        PageText *t = pagetext_load(s->d, (s->from + i) % n, 0);
        find_in(t, needle, nn, b);
        pagetext_free(t);
        if (b->n && GetTickCount64() - sent > 120) {
            ui_post(deliver, b);
            b = k_alloc(sizeof(*b));
            b->s = s;
            sent = GetTickCount64();
        }
    }
    b->last = 1;
    ui_post(deliver, b);
}

void search_stop(void) {
    if (current) InterlockedExchange(&current->cancel, 1);
    current = NULL;
    nmatches = hits = letters = finished = 0;
}

void search_start(Document *d, const char *text, int from) {
    search_stop();
    while (*text == ' ') text++;
    if (!*text || !d->f->text) return;
    Search *s = k_alloc(sizeof(*s));
    document_ref(d);
    s->d = d;
    s->epoch = d->epoch;
    s->needle = k_strdup(text);
    s->from = from;
    current = s;
    job_run(JOB_LATER, work, NULL, s);
}

int search_running(void) { return current != NULL; }
int search_hits(void) { return hits; }
int search_full(void) { return nmatches >= MAX_MATCHES; }
int search_no_text(void) { return finished && !letters; }
int search_matches(const Match **m) {
    *m = matches;
    return nmatches;
}
