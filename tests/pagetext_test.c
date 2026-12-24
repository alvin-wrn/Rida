/* Checks that a passage is found again when the file it was marked in has changed. */
#include "../app/src/doc/pagetext.c"

#include <stdio.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

/* ---- instead of the app ---- */

Ui ui;
void job_run(JobLevel p, JobFn work, JobFn done, void *arg) { (void)p, (void)work, (void)done, (void)arg; }
void document_ref(Document *d) { (void)d; }
void document_unref(Document *d) { (void)d; }

/* A page whose runs are the words of a text, cut also in the middle of some. */
static PageText page_of(const char *s) {
    PageText t = {0};
    while (*s) {
        size_t n = strcspn(s, " |");
        TextRun r = {0};
        r.s = k_strndup(s, n + (s[n] == ' '));
        r.chars = char_count(r.s);
        r.line_end = s[n] == '|';
        K_PUSH(t.runs, t.n, t.cap, r);
        s += n + (s[n] != 0);
    }
    return t;
}

static void leave(PageText *t) {
    for (int i = 0; i < t->n; i++) k_free(t->runs[i].s);
    k_free(t->runs);
}

/* The passage goes from character a to b, spaces apart. Afterwards it is the last text. */
static void follow(const char *text, const char *quote, int a, int b, int moves, const char *now) {
    PageText t = page_of(text);
    int moved = pagetext_follow(&t, quote, &a, &b);
    KBuf out = {0}, want = {0}, got = {0};
    pagetext_copy(&t, pagetext_at(&t, a, 0), pagetext_at(&t, b, 1), &out);
    squeeze(&got, k_buf_cstr(&out));
    squeeze(&want, now);
    checks++;
    if (moved != moves || strcmp(k_buf_cstr(&got), k_buf_cstr(&want))) bad++, printf("FAIL %s\n  moved %d, is now %s, not %s\n", text, moved, k_buf_cstr(&out), now);
    k_buf_free(&out);
    k_buf_free(&want);
    k_buf_free(&got);
    leave(&t);
}

int main(void) {
    follow("one two three", "two", 3, 6, 0, "two");
    follow("one t|wo three", "t wo", 3, 6, 0, "two");         /* other lines, the same place */
    follow("zero one two three", "two", 3, 6, 1, "two");      /* something was put before */
    follow("two three", "two", 3, 6, 1, "two");               /* or taken away */
    follow("a two b c d e f two g", "two", 12, 15, 1, "two"); /* the nearest one */
    follow("\xC3\xB1\xC3\xB1 \xC3\xA1 dos tres", "dos tr\xC3\xA9s", 1, 8, 0, "\xC3\xB1\xC3\xA1" "dostr");
    follow("\xC3\xB1\xC3\xB1 \xC3\xA1 \xE4\xB8\xAD\xE6\x96\x87 tres", "\xE4\xB8\xAD\xE6\x96\x87", 0, 2, 1, "\xE4\xB8\xAD\xE6\x96\x87");
    follow("one two three", "four", 3, 6, 0, "two");          /* it is gone: it stays where it was */
    follow("one two three", "", 3, 6, 0, "two");
    follow("one two three", NULL, 3, 6, 0, "two");
    follow("one two", "two three", 3, 6, 0, "two");           /* the page ends before */
    /* a long one that was corrected inside: from how it starts to how it ends */
    static const char old[] = "The quick brown fox jumps over the lazy dog and runs away from the farm as fast as it can, until the night falls over the quiet hills of the north and nobody sees it";
    static const char now[] = "Preface. The quick brown fox jumps over the lazy dog and runs away from the farm VERY fast, until the night falls over the quiet hills of the north and nobody sees it any more.";
    follow(now, old, 0, 40, 1, "The quick brown fox jumps over the lazy dog and runs away from the farm VERY fast, until the night falls over the quiet hills of the north and nobody sees it");
    PageText none = {0};
    int a = 3, b = 6;
    CHECK(!pagetext_follow(&none, "two", &a, &b) && a == 3 && b == 6);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
