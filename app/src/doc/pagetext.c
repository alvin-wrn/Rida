#include "doc/pagetext.h"

#include "core/jobs.h"

#include <math.h>

#define SLOTS 48

typedef struct Slot {
    int page; /* -1 = free */
    PageText *t;
    int pending;
    double used;
} Slot;

static Slot slots[SLOTS];
static int ready;

static int char_count(const char *s) {
    int n = 0;
    for (; *s; s++) n += ((u8)*s & 0xC0) != 0x80;
    return n;
}

static const char *char_at(const char *s, int i) {
    while (*s && i > 0) {
        s++;
        while (((u8)*s & 0xC0) == 0x80) s++;
        i--;
    }
    return s;
}

static int on_run(void *u, const RidaTextRun *r) {
    PageText *t = u;
    if (!r->utf8 || (!*r->utf8 && !r->line_end)) return 1;
    TextRun x = {k_strdup(r->utf8), char_count(r->utf8), r->x, r->y, r->w, r->h, r->line_end};
    K_PUSH(t->runs, t->n, t->cap, x);
    return t->n < 200000;
}

static int on_link(void *u, const RidaLink *l) {
    PageText *t = u;
    PageLink k = {r_make(l->x, l->y, l->w, l->h), l->page, l->target_y, l->uri ? k_strdup(l->uri) : NULL};
    K_PUSH(t->links, t->nlinks, t->clinks, k);
    return t->nlinks < 20000;
}

/* What is left between a word that ends in a space and the next one, or -1. */
static float left_over(const PageText *t, int i) {
    const TextRun *r = &t->runs[i], *next = r + 1;
    size_t len = strlen(r->s);
    if (i + 1 >= t->n || !len || r->s[len - 1] != ' ' || r->line_end || fabsf(next->y - r->y) > r->h * 0.5f) return -1;
    float gap = next->x - r->x - r->w;
    return gap < r->h * 2.5f ? K_MAX(gap, 0) : -1;
}

/* Recognised text is often narrower than the print over it. When most words of
 * a page fall short, they are widened towards the next one so that marking
 * covers them. In other documents the space already reaches the next word. */
static void cover_print(PageText *t) {
    int words = 0, narrow = 0;
    for (int i = 0; i < t->n; i++) {
        float g = left_over(t, i);
        words += g >= 0;
        narrow += g > t->runs[i].h * 0.15f;
    }
    if (narrow * 2 <= words) return;
    for (int i = 0; i < t->n; i++) {
        float g = left_over(t, i);
        if (g > 0) t->runs[i].w += K_MIN(g, t->runs[i].w * 0.4f);
    }
}

PageText *pagetext_load(Document *d, int page, int with_links) {
    PageText *t = k_alloc(sizeof(*t));
    t->page = page;
    AcquireSRWLockShared(&d->lock);
    if (d->f->text) d->f->text(d->d, page, on_run, t);
    if (with_links && d->f->links) d->f->links(d->d, page, on_link, t);
    ReleaseSRWLockShared(&d->lock);
    cover_print(t);
    return t;
}

void pagetext_free(PageText *t) {
    if (!t) return;
    for (int i = 0; i < t->n; i++) k_free(t->runs[i].s);
    for (int i = 0; i < t->nlinks; i++) k_free(t->links[i].uri);
    k_free(t->runs);
    k_free(t->links);
    k_free(t);
}

typedef struct Load { Document *d; LONG epoch; int page; PageText *t; } Load;

static void load_work(void *arg) {
    Load *l = arg;
    l->t = pagetext_load(l->d, l->page, 1);
}

static void load_done(void *arg) {
    Load *l = arg;
    int kept = 0;
    for (int i = 0; i < SLOTS && ready; i++)
        if (slots[i].pending && slots[i].page == l->page && l->epoch == l->d->epoch) {
            slots[i].t = l->t;
            slots[i].pending = 0;
            kept = 1;
            break;
        }
    if (!kept) pagetext_free(l->t);
    document_unref(l->d);
    k_free(l);
}

void pagetext_clear(void) {
    for (int i = 0; i < SLOTS; i++) {
        pagetext_free(slots[i].t);
        memset(&slots[i], 0, sizeof(Slot));
        slots[i].page = -1;
    }
    ready = 1;
}

const PageText *pagetext_get(Document *d, int page) {
    Slot *s = NULL;
    if (!ready) pagetext_clear();
    for (int i = 0; i < SLOTS; i++) {
        if (slots[i].page == page) {
            slots[i].used = ui.time;
            return slots[i].t;
        }
        if (!slots[i].pending && (!s || slots[i].page < 0 || (s->page >= 0 && slots[i].used < s->used))) s = &slots[i];
    }
    if (!s) return NULL;
    pagetext_free(s->t);
    s->t = NULL;
    s->page = page;
    s->pending = 1;
    s->used = ui.time;
    Load *l = k_alloc(sizeof(*l));
    document_ref(d);
    l->d = d;
    l->epoch = d->epoch;
    l->page = page;
    job_run(JOB_SOON, load_work, load_done, l);
    return NULL;
}

/* ---- positions ---- */

int textpos_compare(TextPos a, TextPos b) {
    if (a.page != b.page) return a.page < b.page ? -1 : 1;
    if (a.run != b.run) return a.run < b.run ? -1 : 1;
    return (a.ch > b.ch) - (a.ch < b.ch);
}

TextPos pagetext_hit(const PageText *t, float x, float y, int *exact) {
    TextPos p = {t->page, 0, 0};
    float best = 1e30f;
    int run = -1;
    if (exact) *exact = 0;
    for (int i = 0; i < t->n; i++) {
        const TextRun *r = &t->runs[i];
        float dx = x < r->x ? r->x - x : x > r->x + r->w ? x - r->x - r->w : 0;
        float dy = y < r->y ? r->y - y : y > r->y + r->h ? y - r->y - r->h : 0;
        float d = dx + dy * 6; /* being on the right line matters more */
        if (d < best) best = d, run = i;
    }
    if (run < 0) return p;
    const TextRun *r = &t->runs[run];
    if (exact) *exact = best == 0;
    p.run = run;
    p.ch = r->w > 0 ? K_CLAMP((int)((x - r->x) / r->w * (float)r->chars + 0.5f), 0, r->chars) : 0;
    return p;
}

static int word_char(const char *s) {
    u32 c = k_utf8_next(&s, NULL);
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (c >= 0xC0 && !(c >= 0x2000 && c < 0x2070) && c != 0x3000 && c != 0x3001 && c != 0x3002);
}

void pagetext_word(const PageText *t, TextPos p, TextPos *a, TextPos *b) {
    *a = *b = p;
    if (p.run >= t->n) return;
    const TextRun *r = &t->runs[p.run];
    if (p.ch >= r->chars && p.ch > 0) p.ch--;
    int i = p.ch, k = p.ch;
    while (i > 0 && word_char(char_at(r->s, i - 1)) && word_char(char_at(r->s, p.ch))) i--;
    while (k < r->chars && word_char(char_at(r->s, k))) k++;
    if (k == p.ch) k = K_MIN(p.ch + 1, r->chars);
    a->ch = i;
    b->ch = k;
}

void pagetext_line(const PageText *t, TextPos p, TextPos *a, TextPos *b) {
    *a = *b = p;
    if (p.run >= t->n) return;
    while (a->run > 0 && !t->runs[a->run - 1].line_end) a->run--;
    while (b->run < t->n - 1 && !t->runs[b->run].line_end) b->run++;
    a->ch = 0;
    b->ch = t->runs[b->run].chars;
}

static int blank(u32 c) { return c <= ' ' || c == 0xA0 || c == 0xAD || (c >= 0x2000 && c <= 0x200B); }

int pagetext_index(const PageText *t, TextPos p) {
    int n = 0;
    for (int i = 0; i < t->n && i <= p.run; i++) {
        const char *s = t->runs[i].s;
        for (int k = 0; *s && (i < p.run || k < p.ch); k++) n += !blank(k_utf8_next(&s, NULL));
    }
    return n;
}

/* `end`: just after character number `index` instead of just before the next */
TextPos pagetext_at(const PageText *t, int index, int end) {
    TextPos p = {t->page, 0, 0};
    int n = 0;
    if (end && index > 0) index--;
    for (int i = 0; i < t->n; i++) {
        const char *s = t->runs[i].s;
        for (int k = 0; *s; k++)
            if (!blank(k_utf8_next(&s, NULL)) && n++ == index) {
                p.run = i;
                p.ch = k + end;
                return p;
            }
    }
    p.run = K_MAX(t->n - 1, 0);
    p.ch = t->n ? t->runs[p.run].chars : 0;
    return p;
}

static int still_there(const PageText *t, const char *quote, int a) {
    TextPos p = pagetext_at(t, a, 0);
    for (int i = p.run; i < t->n; i++) {
        const char *s = i == p.run ? char_at(t->runs[i].s, p.ch) : t->runs[i].s;
        while (*s) {
            u32 c = k_utf8_next(&s, NULL), q = ' ';
            if (blank(c)) continue;
            while (*quote && blank(q = k_utf8_next(&quote, NULL))) {}
            if (blank(q)) return 1;
            if (q != c) return 0;
        }
    }
    while (*quote && blank(k_utf8_next(&quote, NULL))) {}
    return !*quote;
}

static void squeeze(KBuf *b, const char *s) {
    while (*s) {
        const char *from = s;
        if (!blank(k_utf8_next(&s, NULL))) k_buf_append(b, from, (size_t)(s - from));
    }
}

static int letters(const char *s, size_t n) {
    int k = 0;
    for (size_t i = 0; i < n; i++) k += (s[i] & 0xC0) != 0x80;
    return k;
}

/* Where q is, the nearest to t. -1 = nowhere. */
static ptrdiff_t nearest(const char *s, const char *q, ptrdiff_t at) {
    ptrdiff_t best = -1;
    for (const char *p = strstr(s, q); p; p = strstr(p + 1, q)) {
        ptrdiff_t i = p - s;
        if (best >= 0 && llabs((long long)(i - at)) >= llabs((long long)(best - at))) break; /* from here on, farther */
        best = i;
    }
    return best;
}

int pagetext_follow(const PageText *t, const char *quote, int *a, int *b) {
    enum { PART = 48 };
    if (!quote || !*quote || !t->n || still_there(t, quote, *a)) return 0;
    KBuf page = {0}, want = {0};
    for (int i = 0; i < t->n; i++) squeeze(&page, t->runs[i].s);
    squeeze(&want, quote);
    const char *s = k_buf_cstr(&page), *q = k_buf_cstr(&want);
    ptrdiff_t at = 0, from = -1, to = -1, n = (ptrdiff_t)want.len;
    for (int k = 0; s[at] && k < *a; k++)
        do at++;
        while ((s[at] & 0xC0) == 0x80);
    if (n && (from = nearest(s, q, at)) >= 0) {
        to = from + n;
    } else if (n > 2 * PART) { /* changed inside: from how it starts to how it ends */
        const char *end = q + n - PART;
        while ((*end & 0xC0) == 0x80) end++;
        char start[PART + 1];
        int cut = PART;
        while ((q[cut] & 0xC0) == 0x80) cut--;
        memcpy(start, q, (size_t)cut);
        start[cut] = 0;
        from = nearest(s, start, at);
        const char *z = from >= 0 ? strstr(s + from, end) : NULL;
        to = z ? z - s + (ptrdiff_t)strlen(end) : -1;
        if (to - from > 3 * n) to = -1;
    }
    int moved = from >= 0 && to > from;
    if (moved) {
        *a = letters(s, (size_t)from);
        *b = *a + letters(s + from, (size_t)(to - from));
    }
    k_buf_free(&page);
    k_buf_free(&want);
    return moved;
}

R pagetext_rect(const TextRun *r, int from, int to) {
    float n = (float)K_MAX(r->chars, 1);
    return r_make(r->x + r->w * (float)from / n, r->y, r->w * (float)(to - from) / n, r->h);
}

void pagetext_copy(const PageText *t, TextPos a, TextPos b, KBuf *out) {
    for (int i = 0; i < t->n; i++) {
        const TextRun *r = &t->runs[i];
        TextPos s = {t->page, i, 0}, e = {t->page, i, r->chars};
        if (textpos_compare(e, a) < 0 || textpos_compare(s, b) > 0) continue;
        int from = textpos_compare(s, a) < 0 ? a.ch : 0, to = textpos_compare(e, b) > 0 ? b.ch : r->chars;
        const char *p = char_at(r->s, from), *q = char_at(r->s, to);
        k_buf_append(out, p, (size_t)(q - p));
        if (to == r->chars && textpos_compare(e, b) < 0) {
            if (r->line_end) {
                k_buf_byte(out, '\n');
            } else if (i + 1 < t->n && out->len && out->data[out->len - 1] != ' ' && t->runs[i + 1].s[0] != ' ' &&
                       t->runs[i + 1].x > r->x + r->w + r->h * 0.12f) {
                k_buf_byte(out, ' '); /* words set apart without a space character */
            }
        }
    }
}
