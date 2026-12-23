/*
 * Headings are lines set larger than the running text. What repeats from page
 * to page (running heads) or is too frequent to be a heading is left out: no
 * contents at all are better than wrong ones.
 */
#include "doc/headings.h"

#include "doc/pagetext.h"

#include <math.h>
#include <stdlib.h>

#define MAX_LINES 3000

typedef struct Line { char *text; int page; float y, h; int bad; } Line;

static int cmp_float(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return (x < y) - (x > y);
}

static int letters(const char *s, int *word) {
    int n = 0, run = 0;
    *word = 0;
    while (*s) {
        u32 c = k_utf8_next(&s, NULL);
        int is = (c | 32) - 'a' < 26 || c >= 0xC0;
        n += is;
        run = is ? run + 1 : 0;
        *word = K_MAX(*word, c >= 0x3040 ? 4 : run);
    }
    return n;
}

int headings_find(Document *d, Heading **out, const volatile LONG *cancel) {
    float weight[128] = {0}; /* characters by height, in half units */
    Line *v = NULL;
    int n = 0, cap = 0, pages = d->f->page_count(d->d), sample = K_MIN(pages, 60);
    *out = NULL;
    if (!d->f->text || pages < 5) return 0;
    for (int i = 0; i < sample && !*cancel; i++) {
        PageText *t = pagetext_load(d, (int)((i64)i * pages / sample), 0);
        for (int k = 0; k < t->n; k++) weight[K_CLAMP((int)(t->runs[k].h * 2), 0, 127)] += (float)t->runs[k].chars;
        pagetext_free(t);
    }
    int body = 0;
    for (int i = 1; i < 128; i++)
        if (weight[i] > weight[body]) body = i;
    if (!body || weight[body] < 500) return 0;
    float limit = (float)body / 2 * 1.18f + 0.5f;
    for (int i = 0; i < pages && !*cancel && n < MAX_LINES; i++) {
        PageText *t = pagetext_load(d, i, 0);
        for (int k = 0; k < t->n;) {
            KBuf b = {0};
            float h = 1e9f, y = t->runs[k].y;
            int chars = 0;
            do { /* one line */
                const TextRun *r = &t->runs[k];
                if (b.len && k && r->x > t->runs[k - 1].x + t->runs[k - 1].w + r->h * 0.12f) k_buf_byte(&b, ' ');
                k_buf_str(&b, r->s);
                if (r->chars > 1) h = K_MIN(h, r->h);
                y = K_MIN(y, r->y);
                chars += r->chars;
            } while (!t->runs[k++].line_end && k < t->n && chars < 400);
            char *s = k_buf_cstr(&b);
            int word, abc = letters(s, &word); /* formulas and scraps of a scan have no real words */
            if (h < 1e8f && h >= limit && chars >= 3 && chars <= 120 && word >= 4 && abc * 10 >= chars * 6) {
                Line *p = n ? &v[n - 1] : NULL;
                /* a title in two lines is one title */
                if (p && p->page == i && fabsf(p->h - h) < 0.6f && y > p->y && y - p->y < h * 1.9f && strlen(p->text) + strlen(s) < 200) {
                    KBuf j = {0};
                    k_buf_fmt(&j, "%s %s", p->text, s);
                    k_free(p->text);
                    p->text = k_buf_cstr(&j);
                    p->y = y;
                    k_free(s);
                } else {
                    Line l = {s, i, y, h, 0};
                    K_PUSH(v, n, cap, l);
                }
            } else {
                k_free(s);
            }
        }
        pagetext_free(t);
    }
    for (int i = 0; i < n; i++) {
        int same = 0;
        for (int k = 0; k < n; k++) same += !k_stricmp(v[i].text, v[k].text);
        v[i].bad = same > 2;
    }
    /* sizes, largest first, become levels */
    float sizes[MAX_LINES], levels[8];
    int ns = 0, nl = 0, good = 0;
    for (int i = 0; i < n && ns < MAX_LINES; i++)
        if (!v[i].bad) sizes[ns++] = v[i].h, good++;
    qsort(sizes, (size_t)ns, sizeof(float), cmp_float);
    for (int i = 0; i < ns && nl < 8; i++)
        if (!nl || sizes[i] < levels[nl - 1] * 0.93f) levels[nl++] = sizes[i];
    int made = 0;
    int deepest = 0; /* a few lines of the cover are not a table of contents */
    for (int i = 0; i < n; i++)
        if (!v[i].bad) deepest = K_MAX(deepest, v[i].page);
    if (good >= 3 && good <= pages * 3 && deepest >= pages / 3 && !*cancel) {
        Heading *o = k_alloc((size_t)good * sizeof(*o));
        for (int i = 0; i < n; i++) {
            if (v[i].bad) continue;
            int level = 0;
            while (level + 1 < nl && v[i].h < levels[level] * 0.93f) level++;
            Heading x = {v[i].text, K_MIN(level, 3), v[i].page, v[i].y};
            v[i].text = NULL;
            o[made++] = x;
        }
        *out = o;
    }
    for (int i = 0; i < n; i++) k_free(v[i].text);
    k_free(v);
    return made;
}
