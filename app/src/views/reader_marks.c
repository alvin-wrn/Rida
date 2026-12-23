/* Selection, highlights and bookmarks: what the reader leaves on the page. */
#include "addons/extensions.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "platform/shell.h"
#include "platform/speech.h"
#include "ui/icon.h"
#include "views/reader_state.h"

#include <stdio.h>
#include <stdlib.h>

#define FEW_PAGES 8 /* text of more pages than this is gathered by a worker */

const u32 highlight_colors[4] = {0xFFE8B84A, 0xFF7DBB6A, 0xFF6BA6DC, 0xFFE07F9C};

static void order(TextPos *a, TextPos *b) {
    *a = rd.sel_a;
    *b = rd.sel_b;
    if (textpos_compare(*a, *b) > 0) *a = rd.sel_b, *b = rd.sel_a;
}

/* Extensions get the text at once, so a huge selection is cut for them; copying
 * goes another way and never cuts. */
char *reader_selection(void) {
    KBuf b = {0};
    TextPos a, z;
    if (rd.doc && rd.has_selection) {
        order(&a, &z);
        for (int p = a.page; p <= z.page && p < rd.n && p < a.page + FEW_PAGES; p++) {
            const PageText *t = pagetext_get(rd.doc, p);
            PageText *own = t ? NULL : pagetext_load(rd.doc, p, 0);
            pagetext_copy(t ? t : own, a, z, &b);
            pagetext_free(own);
        }
    }
    return k_buf_cstr(&b);
}

static void selection_event(void) {
    char *s = reader_selection();
    RidaEvent e;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.type = RIDA_EVENT_SELECTION_CHANGED;
    e.text = s;
    e.page = rd.sel_b.page;
    e.path = rd.path;
    extensions_emit(&e);
    k_free(s);
}

void reader_selected(void) { selection_event(); }

void reader_select_none(void) {
    int had = rd.has_selection;
    rd.has_selection = rd.selecting = 0;
    memset(&rd.sel_bar, 0, sizeof(rd.sel_bar));
    if (had) selection_event();
}

void reader_select_all(void) {
    TextPos a = {0, 0, 0}, b = {rd.n - 1, 1 << 30, 0};
    rd.sel_a = a;
    rd.sel_b = b;
    rd.has_selection = 1;
    rd.selecting = 0;
    selection_event();
}

/* ---- copying ---- */

typedef struct Copy { Document *d; TextPos a, b; KBuf out; } Copy;

static void copy_work(void *arg) {
    Copy *c = arg;
    int n = document_pages(c->d);
    for (int p = c->a.page; p <= c->b.page && p < n; p++) {
        PageText *t = pagetext_load(c->d, p, 0);
        pagetext_copy(t, c->a, c->b, &c->out);
        pagetext_free(t);
    }
}

static void copy_done(void *arg) {
    Copy *c = arg;
    char *s = k_buf_cstr(&c->out);
    if (*s) clipboard_set(s);
    ui_toast(*s ? T(COPIED) : T(NOTHING_TO_COPY));
    k_free(s);
    document_unref(c->d);
    k_free(c);
}

void reader_copy(void) {
    if (!rd.has_selection) return;
    Copy *c = k_alloc(sizeof(*c));
    document_ref(rd.doc);
    c->d = rd.doc;
    order(&c->a, &c->b);
    job_run(JOB_NOW, copy_work, copy_done, c);
}

/* ---- drawing spans of text ---- */

/* Fills the text between two positions wherever it is on screen; *last is the
 * end of it, to put something beside. Returns 0 if none of it is visible. */
static int span(TextPos a, TextPos b, u32 color, R *last) {
    int any = 0;
    for (int i = reader_row_at(rd.scroll), end = reader_last_row(); i <= end; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            const Leaf *l = &rd.leaves[k];
            if (l->page < a.page || l->page > b.page) continue;
            const PageText *t = pagetext_get(rd.doc, l->page);
            if (!t) continue;
            R pr = reader_page_rect(l);
            ui_clip_push(reader_leaf_rect(l));
            for (int j = 0; j < t->n; j++) {
                const TextRun *r = &t->runs[j];
                TextPos s = {l->page, j, 0}, e = {l->page, j, r->chars};
                if (r->y + r->h < l->y0 || r->y > l->y1) continue;
                if (textpos_compare(e, a) <= 0 || textpos_compare(s, b) >= 0) continue;
                int from = textpos_compare(s, a) < 0 ? a.ch : 0, to = textpos_compare(e, b) > 0 ? b.ch : r->chars;
                R q = pagetext_rect(r, from, to);
                const TextRun *after = r + 1;
                TextPos next = {l->page, j + 1, 0};
                if (!r->line_end && j + 1 < t->n && textpos_compare(next, b) < 0 && after->x > q.x + q.w && after->x < q.x + q.w + r->h * 1.5f)
                    q.w = after->x - q.x; /* no gaps between words */
                q = r_make(pr.x + q.x * rd.zoom, pr.y + q.y * rd.zoom, q.w * rd.zoom, q.h * rd.zoom);
                if (!ui_visible(q)) continue;
                ui_fill(q, color, 2);
                *last = q;
                any = 1;
            }
            ui_clip_pop();
        }
    return any;
}

/* Where a highlight is in the present layout. 0 while its text is not loaded. */
static int locate(Highlight *h, TextPos *a, TextPos *b) {
    int stamp = (int)(rd.serial * 4096u + (u32)rd.doc->epoch) + 1;
    if (h->seen_a != stamp) {
        const PageText *t = h->page_a < rd.n ? pagetext_get(rd.doc, h->page_a) : NULL;
        if (t) {
            TextPos p = pagetext_at(t, h->a, 0);
            h->run_a = p.run, h->ch_a = p.ch, h->seen_a = stamp;
        }
    }
    if (h->seen_b != stamp) {
        const PageText *t = h->page_b < rd.n ? pagetext_get(rd.doc, h->page_b) : NULL;
        if (t) {
            TextPos p = pagetext_at(t, h->b, 1);
            h->run_b = p.run, h->ch_b = p.ch, h->seen_b = stamp;
        }
    }
    if (h->seen_a != stamp || h->seen_b != stamp) return 0;
    TextPos pa = {h->page_a, h->run_a, h->ch_a}, pb = {h->page_b, h->run_b, h->ch_b};
    *a = pa;
    *b = pb;
    return 1;
}

int reader_highlight_at(TextPos p) {
    TextPos a, b;
    for (int i = rd.book->nhighlights - 1; i >= 0; i--)
        if (rd.book->highlights[i].page_a <= p.page && rd.book->highlights[i].page_b >= p.page && locate(&rd.book->highlights[i], &a, &b) &&
            textpos_compare(p, a) >= 0 && textpos_compare(p, b) < 0)
            return i;
    return -1;
}

static int cmp_highlight(const void *x, const void *y) {
    const Highlight *a = x, *b = y;
    return a->page_a != b->page_a ? a->page_a - b->page_a : a->a - b->a;
}

static void highlight_add(int color) {
    TextPos a, b;
    order(&a, &b);
    Highlight h;
    memset(&h, 0, sizeof(h));
    PageText *t = pagetext_load(rd.doc, a.page, 0), *u = b.page == a.page ? t : pagetext_load(rd.doc, b.page, 0);
    h.page_a = a.page, h.page_b = b.page;
    h.a = pagetext_index(t, a), h.b = pagetext_index(u, b);
    if (u != t) pagetext_free(u);
    pagetext_free(t);
    h.color = color;
    h.time = time_now();
    h.text = reader_selection();
    if (h.page_a == h.page_b && h.a >= h.b) { /* only spaces */
        k_free(h.text);
        return;
    }
    Book *k = rd.book;
    K_PUSH(k->highlights, k->nhighlights, k->chighlights, h);
    qsort(k->highlights, (size_t)k->nhighlights, sizeof(Highlight), cmp_highlight);
    books_changed();
    reader_select_none();
    rd.editing = -1;
}

void reader_highlight_remove(int i) {
    Book *k = rd.book;
    k_free(k->highlights[i].text);
    k_free(k->highlights[i].note);
    memmove(&k->highlights[i], &k->highlights[i + 1], (size_t)(--k->nhighlights - i) * sizeof(Highlight));
    rd.editing = -1;
    books_changed();
}

/* ---- the bar beside the text ---- */

static R bar_at(R last, float w, float h) {
    R b = r_make(last.x + last.w - w / 2, last.y + last.h + 10, w, h);
    b.x = K_CLAMP(b.x, rd.view.x + 8, K_MAX(rd.view.x + rd.view.w - w - 20, rd.view.x + 8));
    b.y = K_CLAMP(b.y, rd.view.y + 8, K_MAX(rd.view.y + rd.view.h - h - 72, rd.view.y + 8));
    ui_shadow(b, 11, 16, 0.4f);
    ui_fill(b, theme.raised, 11);
    rd.sel_bar = b;
    return r_inset(b, 4, 4);
}

static int swatches(const char *name, R *in, int current) {
    int picked = -1;
    for (int i = 0; i < 4; i++) {
        float h;
        R c = r_left(in, 30);
        if (ui_click(ui_id(name, i), c, &h)) picked = i;
        float s = 16 + 3 * h;
        if (i == current) ui_fill(r_center(c, 26, 26), ui_alpha(highlight_colors[i], 0.35f), 13);
        ui_fill(r_center(c, s, s), highlight_colors[i], s / 2);
    }
    return picked;
}

static void edit_highlight(R last) {
    static int loaded = -1;
    static char note[600];
    Highlight *h = &rd.book->highlights[rd.editing];
    if (loaded != rd.editing) {
        k_strlcpy(note, h->note ? h->note : "", sizeof(note));
        loaded = rd.editing;
    }
    R in = bar_at(last, 330, 88), top = r_top(&in, 36);
    int c = swatches("hl.color", &top, h->color);
    if (c >= 0) h->color = c, books_changed();
    int remove = ui_icon_button(ui_id("hl.remove", 0), r_right(&top, 36), ICON_TRASH, T(REMOVE), 0);
    if (ui_icon_button(ui_id("hl.copy", 0), r_right(&top, 36), ICON_COPY, T(COPY), 0) && h->text) {
        clipboard_set(h->text);
        ui_toast(T(COPIED));
    }
    r_top(&in, 6);
    if (ui_text_field(ui_id("hl.note", 0), in, note, sizeof(note), T(NOTE_HINT), NULL)) book_set(&h->note, note);
    if (ui.focus == ui_id("hl.note", 0) && ui_key(VK_RETURN, 0)) rd.editing = -1, ui_focus(0);
    if (remove) reader_highlight_remove(rd.editing);
    if (rd.editing < 0) loaded = -1;
}

static void selection_bar(R last) {
    ExtCommand c[8];
    int n = extension_commands(RIDA_PLACE_SELECTION, c, 8), run = -1;
    int voice = speech_available();
    float w = 8 + 36 * 3 + 8 + 30 * 4 + (voice ? 36 : 0);
    for (int i = 0; i < n; i++) w += c[i].icon ? 36 : ui_button_width(c[i].title);
    R in = bar_at(last, w, 44);
    if (ui_icon_button(ui_id("sel.copy", 0), r_left(&in, 36), ICON_COPY, T(COPY), 0)) reader_copy();
    if (ui_icon_button(ui_id("sel.find", 0), r_left(&in, 36), ICON_SEARCH, T(FIND), 0)) {
        char *s = reader_selection();
        for (char *p = s; *p; p++)
            if (*p == '\n' || *p == '\r') *p = ' ';
        k_strlcpy(rd.find, s, sizeof(rd.find));
        k_free(s);
        rd.find_open = 1;
        rd.find_at = ui.time;
    }
    if (ui_icon_button(ui_id("sel.web", 0), r_left(&in, 36), ICON_LANGUAGE, T(SEARCH_WEB), 0)) {
        char *s = reader_selection();
        KBuf u = {0};
        k_buf_str(&u, "https://duckduckgo.com/?q=");
        for (const char *p = s; *p && u.len < 900; p++) {
            if ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z')) k_buf_byte(&u, (u8)*p);
            else k_buf_fmt(&u, "%%%02X", (u8)*p);
        }
        char *url = k_buf_cstr(&u);
        open_external(url);
        k_free(url);
        k_free(s);
    }
    if (voice && ui_icon_button(ui_id("sel.speak", 0), r_left(&in, 36), ICON_SPEAK, T(READ_ALOUD), 0)) {
        char *s = reader_selection();
        speech_say(s);
        k_free(s);
    }
    r_left(&in, 8);
    int color = swatches("sel.color", &in, -1);
    for (int i = 0; i < n; i++)
        if (c[i].icon ? ui_icon_button(ui_id("sel.ext", i), r_left(&in, 36), c[i].icon, c[i].title, c[i].selected) : ui_button(ui_id("sel.ext", i), r_left(&in, ui_button_width(c[i].title)), c[i].title, BTN_QUIET, 1)) run = i;
    if (color >= 0) highlight_add(color);
    if (run >= 0) extension_run(c[run]);
}

void reader_selection_draw(void) {
    TextPos a, b;
    R last = {0, 0, 0, 0}, edited = last;
    int editing = 0;
    for (int i = 0; i < rd.book->nhighlights; i++) {
        Highlight *h = &rd.book->highlights[i];
        int shown = 0; /* do not load the text of pages that are not on screen */
        for (int r = reader_row_at(rd.scroll), e = reader_last_row(); r <= e && !shown; r++)
            for (int k = rd.rows[r].first; k < rd.rows[r].first + rd.rows[r].n; k++)
                shown |= rd.leaves[k].page >= h->page_a && rd.leaves[k].page <= h->page_b;
        if (!shown || !locate(h, &a, &b)) continue;
        int seen = span(a, b, ui_alpha(highlight_colors[h->color & 3], i == rd.editing ? 0.55f : 0.36f), &last);
        if (seen && i == rd.editing) edited = last, editing = 1;
    }
    rd.sel_bar.w = 0;
    if (editing) {
        edit_highlight(edited);
        return;
    }
    if (!rd.has_selection) return;
    order(&a, &b);
    if (span(a, b, theme.selection, &last) && !rd.selecting && !reader_float_beside_selection()) selection_bar(last);
}

/* ---- bookmarks ---- */

static void where(int *page, float *offset) {
    reader_anchor_save();
    *page = rd.anchor_page;
    *offset = rd.anchor_offset;
}

int reader_bookmark_here(void) {
    if (!rd.nrows) return -1;
    int from = rd.leaves[rd.rows[reader_row_at(rd.scroll)].first].page;
    for (int i = 0; i < rd.book->nmarks; i++) {
        const Bookmark *m = &rd.book->marks[i];
        if (m->page < from || m->page >= rd.n) continue;
        if (!rd.reflow) {
            if (m->page == rd.page) return i;
            continue;
        }
        double y = reader_locate(m->page, m->offset * rd.pages[m->page].h);
        if (y >= rd.scroll - 2 && y < rd.scroll + (double)rd.view.h - 2) return i;
    }
    return -1;
}

static int cmp_mark(const void *x, const void *y) {
    const Bookmark *a = x, *b = y;
    return a->page != b->page ? a->page - b->page : (a->offset > b->offset) - (a->offset < b->offset);
}

void reader_bookmark_remove(int i) {
    Book *k = rd.book;
    k_free(k->marks[i].label);
    memmove(&k->marks[i], &k->marks[i + 1], (size_t)(--k->nmarks - i) * sizeof(Bookmark));
    books_changed();
}

void reader_bookmark_toggle(void) {
    int i = reader_bookmark_here();
    if (!rd.nrows) return;
    if (i >= 0) {
        reader_bookmark_remove(i);
        ui_toast(T(BOOKMARK_REMOVED));
        return;
    }
    Bookmark m = {0, 0, time_now(), NULL};
    where(&m.page, &m.offset);
    if (!rd.reflow) m.page = rd.page, m.offset = 0;
    /* its name is the first text there */
    const PageText *t = pagetext_get(rd.doc, m.page);
    float y = m.offset * rd.pages[m.page].h;
    KBuf b = {0};
    for (int k = 0; t && k < t->n && b.len < 90; k++) {
        if (t->runs[k].y < y - 2) continue;
        k_buf_str(&b, t->runs[k].s);
        if (t->runs[k].line_end && b.len) k_buf_byte(&b, ' ');
    }
    m.label = k_buf_cstr(&b);
    K_PUSH(rd.book->marks, rd.book->nmarks, rd.book->cmarks, m);
    qsort(rd.book->marks, (size_t)rd.book->nmarks, sizeof(Bookmark), cmp_mark);
    books_changed();
    ui_toast(T(BOOKMARK_ADDED));
}
