/* What needs many pages to be read. In the thread that asked, never in the UI. */
#include "ai/quote.h"
#include "ai/tell.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>

#define LONG_ENOUGH 20000 /* ms */
#define MATCHES 40
#define TOO_MANY 200 /* of a single page: a chapter may be a whole book */
#define PART 24000

static int characters(const PageText *t) {
    TextPos end = {t->page, t->n, 0};
    return pagetext_index(t, end);
}

static int go_on(const Share *s, const Document *d, LONG epoch, ULONGLONG end) {
    return d->epoch == epoch && GetTickCount64() < end && (!s->alive || s->alive(s->user));
}

/* The page that was given or, if none was, the nearest one that has it. */
void share_find_quote(Share *s) {
    Found *f = &s->found;
    const char *quote = k_json_str(s->args, "quote", ""), *until = k_json_str(s->args, "until", NULL);
    int which = (int)k_json_num(s->args, "which", 1), given = k_json_num(s->args, "page", 0) != 0, n = document_pages(f->doc), start = f->page, done = 0, some = 0;
    ULONGLONG end = GetTickCount64() + LONG_ENOUGH;
    for (int i = 0; !done && i < (given ? 1 : 2 * n) && go_on(s, f->doc, f->epoch, end); i++) {
        int page = start + (i & 1 ? (i + 1) / 2 : -i / 2); /* here, next, previous... */
        if (page < 0 || page >= n) continue;
        PageText *t = pagetext_load(f->doc, page, 0);
        f->times = t ? quote_find(t, quote, until, which, &f->a, &f->b) : 0;
        some |= t && t->n;
        if (f->times) {
            KBuf b = {0};
            quote_copy(t, f->a, f->b, &b);
            f->text = k_buf_cstr(&b);
            f->page = page;
            done = 1;
        }
        pagetext_free(t);
    }
    if (done) return;
    char m[400];
    snprintf(m, sizeof(m), "%s. Nothing was done. Copy a few words exactly as `read_text` gives them, from a single page, without \"...\" in the middle: for a long passage, `quote` is its beginning and `until` its end.%s",
             given ? "That text is not in that page" : "That text is not in the document", some ? "" : " The page has no text (scanned): use `area` instead of `quote`.");
    share_refuse(s, "quote_not_found", m);
}

void share_find(Share *s) {
    KBuf *b = &s->text;
    const char *query = k_json_str(s->args, "query", "");
    Folded q = {0};
    int n = document_pages(s->doc), found = 0, page = s->page, letters = 0, cut = 0;
    ULONGLONG end = GetTickCount64() + LONG_ENOUGH;
    folded_text(&q, query);
    if (!q.n) {
        folded_free(&q);
        share_refuse(s, "bad_argument", "`query` is needed: the words to look for.");
        return;
    }
    b->len = 0;
    k_buf_byte(b, '{');
    text(b, "query", query);
    key(b, "matches");
    k_buf_byte(b, '[');
    for (; page < n && found < MATCHES && go_on(s, s->doc, s->epoch, end); page++) {
        PageText *t = pagetext_load(s->doc, page, 0);
        Folded p = {0};
        folded_page(&p, t);
        letters += p.n;
        int all = t && t->n ? characters(t) : 0;
        for (int i = folded_find(&p, &q, 0); i >= 0; i = folded_find(&p, &q, i + q.n)) {
            KBuf c = {0};
            if (found == TOO_MANY) {
                cut = 1;
                break;
            }
            quote_copy(t, K_MAX(p.at[i] - 70, 0), K_MIN(p.at[i + q.n - 1] + 71, all), &c);
            k_buf_str(b, found++ ? ",\n{" : "\n{");
            whole(b, "page", page + 1);
            text(b, "text", k_buf_cstr(&c));
            k_buf_byte(b, '}');
            k_buf_free(&c);
        }
        folded_free(&p);
        pagetext_free(t);
    }
    k_buf_byte(b, ']');
    whole(b, "count", found);
    whole(b, "pages_searched", page - s->page);
    yes(b, "cut", cut);
    yes(b, "pages_have_text", letters > 0);
    if (page < n) whole(b, "next_page", page + 1);
    else nothing(b, "next_page");
    k_buf_byte(b, '}');
    folded_free(&q);
}

/* Page after page, as many as fit. */
void share_document(Share *s) {
    KBuf *b = &s->text;
    int n = document_pages(s->doc), page = s->page, some = 0;
    size_t size = 0;
    ULONGLONG end = GetTickCount64() + LONG_ENOUGH;
    b->len = 0;
    k_buf_byte(b, '{');
    text(b, "what", "document");
    whole(b, "page_count", n);
    key(b, "pages");
    k_buf_byte(b, '[');
    for (; page < n && go_on(s, s->doc, s->epoch, end); page++) {
        PageText *t = pagetext_load(s->doc, page, 0);
        KBuf c = {0};
        TextPos a = {page, 0, 0}, z = {page, 1 << 30, 0};
        if (t) pagetext_copy(t, a, z, &c);
        pagetext_free(t);
        if (some && size + c.len > PART) {
            k_buf_free(&c);
            break;
        }
        size += c.len;
        char *p = k_buf_cstr(&c);
        size_t cut = K_MIN(c.len, (size_t)PART);
        while (cut < c.len && cut && ((u8)p[cut] & 0xC0) == 0x80) cut--;
        int too_long = cut < c.len;
        p[cut] = 0;
        k_buf_str(b, some++ ? ",\n{" : "\n{");
        whole(b, "page", page + 1);
        text(b, "text", p);
        yes(b, "text_cut", too_long);
        k_buf_byte(b, '}');
        k_buf_free(&c);
    }
    k_buf_byte(b, ']');
    if (page < n) whole(b, "next_page", page + 1);
    else nothing(b, "next_page");
    k_buf_byte(b, '}');
}
