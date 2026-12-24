/* Selection, highlights and bookmarks: what the reader leaves on the page. */
#include "addons/extensions.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/websearch.h"
#include "platform/shell.h"
#include "platform/speech.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"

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

static int web_menu; /* the ways of searching the web are open */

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
    rd.has_selection = rd.selecting = web_menu = 0;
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
 * end of it, to put something beside, and *all is made to hold all of it (NULL =
 * not needed). Returns 0 if none of it is visible. */
static int span(TextPos a, TextPos b, u32 color, R *last, R *all) {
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
                if (all) *all = any ? r_union(*all, q) : q;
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
            if (h->page_a == h->page_b && pagetext_follow(t, h->text, &h->a, &h->b)) h->seen_b = 0, books_changed();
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

int reader_spot_draw(Highlight *h, u32 color, R *last, R *all) {
    TextPos a, b;
    return h->page_a < rd.n && h->page_b < rd.n && locate(h, &a, &b) && span(a, b, color, last, all);
}

int reader_spot_has(Highlight *h, TextPos p) {
    TextPos a, b;
    return locate(h, &a, &b) && textpos_compare(p, a) >= 0 && textpos_compare(p, b) < 0;
}

int reader_selection_spot(Highlight *out) {
    TextPos a, b;
    Highlight h;
    if (!rd.has_selection) return 0;
    order(&a, &b);
    memset(&h, 0, sizeof(h));
    a.page = K_CLAMP(a.page, 0, rd.n - 1), b.page = K_CLAMP(b.page, 0, rd.n - 1);
    PageText *t = pagetext_load(rd.doc, a.page, 0), *u = b.page == a.page ? t : pagetext_load(rd.doc, b.page, 0);
    h.page_a = a.page, h.page_b = b.page;
    h.a = pagetext_index(t, a), h.b = pagetext_index(u, b);
    if (u != t) pagetext_free(u);
    pagetext_free(t);
    if (h.page_a == h.page_b && h.a >= h.b) return 0; /* only spaces */
    h.text = reader_selection();
    *out = h;
    return 1;
}

void reader_highlight_keep(const Highlight *h) {
    Book *k = rd.book;
    Highlight own = *h;
    own.time = time_now();
    K_PUSH(k->highlights, k->nhighlights, k->chighlights, own);
    qsort(k->highlights, (size_t)k->nhighlights, sizeof(Highlight), cmp_highlight);
    books_changed();
    rd.editing = -1;
}

void reader_highlight(int color) {
    static int last;
    Highlight h;
    if (color < 0) color = last;
    last = color;
    if (!reader_selection_spot(&h)) return;
    h.color = color;
    reader_highlight_keep(&h);
    reader_select_none();
}

/* The last thing removed, while the message that offers it back is there. */
static struct { Book *from; int kind; Highlight h; Bookmark m; } gone; /* kind: 1 = h, 2 = m */

static void forget(void) {
    if (gone.kind == 1) k_free(gone.h.text), k_free(gone.h.note);
    if (gone.kind == 2) k_free(gone.m.label);
    gone.kind = 0;
}

static int cmp_mark(const void *x, const void *y);

static void bring_back(void *user) {
    Book *k = gone.from;
    (void)user;
    if (gone.kind == 1) {
        gone.h.seen_a = gone.h.seen_b = 0;
        K_PUSH(k->highlights, k->nhighlights, k->chighlights, gone.h);
        qsort(k->highlights, (size_t)k->nhighlights, sizeof(Highlight), cmp_highlight);
        rd.editing = -1;
    } else if (gone.kind == 2) {
        K_PUSH(k->marks, k->nmarks, k->cmarks, gone.m);
        qsort(k->marks, (size_t)k->nmarks, sizeof(Bookmark), cmp_mark);
    }
    gone.kind = 0;
    books_changed();
}

void reader_highlight_remove(int i) {
    Book *k = rd.book;
    forget();
    gone.from = k, gone.kind = 1, gone.h = k->highlights[i];
    ui_toast_offer(T(HIGHLIGHT_REMOVED), T(UNDO), bring_back, NULL);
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

/* The ways of searching the web that suit this text, under the bar. */
static void web_choices(const char *text) {
    int n, shown = 1;
    const WebRule *v = web_rules(&n), *pick = NULL;
    char *q[WEB_RULES + 1], site[80];
    q[0] = web_question(NULL, text);
    for (int i = 0; i < n; i++) shown += (q[i + 1] = web_question(&v[i], text)) != NULL;
    float h = (float)shown * 46 + 12;
    R bar = rd.sel_bar, box = r_make(bar.x, bar.y + bar.h + 6, 340, h);
    if (box.y + h > rd.view.y + rd.view.h - 8) box.y = bar.y - h - 6;
    box.x = K_CLAMP(box.x, rd.view.x + 8, K_MAX(rd.view.x + rd.view.w - box.w - 20, rd.view.x + 8));
    ui_shadow(box, 11, 16, 0.4f);
    ui_fill(box, theme.raised, 11);
    R in = r_inset(box, 6, 6);
    int chosen = -1;
    for (int i = 0; i <= n; i++) {
        float over;
        if (!q[i]) continue;
        R row = r_top(&in, 46);
        if (ui_click(ui_id("sel.rule", i), row, &over)) chosen = i;
        ui_fill(row, ui_alpha(theme.hover, over), 8);
        row = r_inset(row, 10, 5);
        web_site_name(i && web_address_valid(v[i - 1].site) ? v[i - 1].site : web_engine(), site, sizeof(site));
        R top = r_top(&row, row.h / 2);
        ui_text(r_right(&top, K_MIN(ui_text_width(site, FONT_SMALL) + 6, 130)), site, FONT_SMALL, theme.muted, UI_RIGHT);
        ui_text(top, !i ? T(WEB_AS_IS) : v[i - 1].name[0] ? v[i - 1].name : v[i - 1].query, FONT_STRONG, theme.text, UI_LEFT);
        ui_text(row, q[i], FONT_SMALL, theme.muted, UI_LEFT);
    }
    if (chosen > 0) pick = &v[chosen - 1];
    if (chosen >= 0) web_open(pick, text), web_menu = 0;
    for (int i = 0; i <= n; i++) k_free(q[i]);
    /* the page must not take the clicks meant for either of them */
    float y0 = K_MIN(bar.y, box.y), y1 = K_MAX(bar.y + bar.h, box.y + box.h), x0 = K_MIN(bar.x, box.x), x1 = K_MAX(bar.x + bar.w, box.x + box.w);
    rd.sel_bar = r_make(x0, y0, x1 - x0, y1 - y0);
}

static void selection_bar(R last) {
    int rules;
    web_rules(&rules);
    ExtCommand c[8];
    int n = extension_commands(RIDA_PLACE_SELECTION, c, 8), run = -1;
    int voice = speech_available();
    float w = 8 + 36 * 3 + 8 + 30 * 4 + (voice ? 36 : 0) + (rules ? 20 : 0) + (reader_can_ask() ? 36 : 0);
    for (int i = 0; i < n; i++) w += c[i].icon ? 36 : ui_button_width(c[i].title);
    R in = bar_at(last, w, 44);
    if (reader_can_ask() && ui_icon_button(ui_id("sel.ask", 0), r_left(&in, 36), ICON_COMPANION, T(AI_ASK_THIS), 0)) {
        reader_ask();
        return;
    }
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
        web_open(web_rule_for(s), s);
        k_free(s);
    }
    if (rules && ui_icon_button(ui_id("sel.rules", 0), r_left(&in, 20), web_menu ? ICON_UP : ICON_DOWN, T(WEB_CHOOSE), web_menu)) web_menu = !web_menu;
    if (voice && ui_icon_button(ui_id("sel.speak", 0), r_left(&in, 36), ICON_SPEAK, T(READ_ALOUD), 0)) {
        char *s = reader_selection();
        speech_language(NULL, NULL, 0);
        speech_say(s);
        k_free(s);
    }
    r_left(&in, 8);
    int color = swatches("sel.color", &in, -1);
    for (int i = 0; i < n; i++)
        if (c[i].icon ? ui_icon_button(ui_id("sel.ext", i), r_left(&in, 36), c[i].icon, c[i].title, c[i].selected) : ui_button(ui_id("sel.ext", i), r_left(&in, ui_button_width(c[i].title)), c[i].title, BTN_QUIET, 1)) run = i;
    if (color >= 0) reader_highlight(color);
    if (run >= 0) extension_run(c[run]);
    if (web_menu && rules) {
        char *s = reader_selection();
        web_choices(s);
        k_free(s);
    }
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
        int seen = span(a, b, ui_alpha(highlight_colors[h->color & 3], i == rd.editing ? 0.55f : 0.36f), &last, NULL);
        if (seen && i == rd.editing) edited = last, editing = 1;
    }
    rd.sel_bar.w = 0;
    if (editing) {
        edit_highlight(edited);
        return;
    }
    if (!rd.has_selection) return;
    order(&a, &b);
    if (span(a, b, theme.selection, &last, NULL) && !rd.selecting && !reader_float_beside_selection()) selection_bar(last);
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
    forget();
    gone.from = k, gone.kind = 2, gone.m = k->marks[i];
    ui_toast_offer(T(BOOKMARK_REMOVED), T(UNDO), bring_back, NULL);
    memmove(&k->marks[i], &k->marks[i + 1], (size_t)(--k->nmarks - i) * sizeof(Bookmark));
    books_changed();
}

void reader_bookmark_toggle(void) {
    int i = reader_bookmark_here();
    if (!rd.nrows) return;
    if (i >= 0) {
        reader_bookmark_remove(i);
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
