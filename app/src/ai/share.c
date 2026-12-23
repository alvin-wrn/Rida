/* What is on the screen, told in JSON; and the text of the document. UI thread,
 * but for share_finish. */
#include "ai/share.h"

#include "addons/formats.h"
#include "core/paths.h"
#include "platform/window.h"
#include "views/reader_state.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

#define PART 24000    /* of a long page, each time */
#define SEEN 6000     /* of what is visible, in `look` */
#define REST 600      /* ms that the mouse, or the page, has to be still to count */

static volatile LONG moment = 1;
/* The place of the page that was last under the mouse. */
static struct { int page; float x, y; ULONGLONG at; int told, here; } finger = {-1, 0, 0, 0, 1, 0};
static float mouse_x = -1, mouse_y = -1; /* last place inside the window */

long share_moment(void) { return moment; }

/* ---- following ---- */

static const Leaf *leaf_under(float x, float y) {
    if (!rd.nrows || !rd.nleaves) return NULL;
    const Row *r = &rd.rows[reader_row_at(rd.scroll + (double)(y - rd.view.y))];
    const Leaf *l = &rd.leaves[r->first];
    if (r->n > 1 && x >= reader_leaf_rect(l + 1).x) l++;
    return r_has(reader_leaf_rect(l), x, y) ? l : NULL;
}

static int reading(void) { return app_view() == VIEW_READER && rd.doc && rd.n > 0; }

void share_track(void) {
    static u64 last;
    static const Document *doc;
    static LONG epoch;
    static ULONGLONG scrolled_at;
    static double scroll, settled;
    struct { TextPos a, b; double scroll; int view, selected, library; u32 serial; } now;
    memset(&now, 0, sizeof(now)); /* it is compared whole */
    now.view = app_view();
    now.serial = rd.serial;
    if (reading()) {
        if (fabs(rd.scroll - scroll) > 0.5) scroll = rd.scroll, scrolled_at = GetTickCount64();
        if (scroll != settled) {
            if (GetTickCount64() - scrolled_at > REST) settled = scroll;
            else ui.animating = 1; /* so that there is a frame to notice it */
        }
        now.scroll = settled;
        if (rd.has_selection && !rd.selecting) now.selected = 1, now.a = rd.sel_a, now.b = rd.sel_b;
    }
    if (now.view == VIEW_LIBRARY) now.library = share_library_state();
    u64 h = k_hash(&now, sizeof(now), 0);
    if (h != last) last = h, InterlockedIncrement(&moment);
    LONG layout = rd.doc ? rd.doc->epoch : 0;
    if (doc != rd.doc || epoch != layout) doc = rd.doc, epoch = layout, finger.page = -1; /* its place is no longer the same */

    finger.here = 0;
    if (ui.mx >= 0) {
        mouse_x = ui.mx, mouse_y = ui.my;
        int over = !ui.blocked && reading() && r_has(rd.view, ui.mx, ui.my);
        for (int i = 0; i < READER_HOLES && over; i++) over = !r_has(reader_overlay_hole(i), ui.mx, ui.my);
        const Leaf *l = over ? leaf_under(ui.mx, ui.my) : NULL;
        if (l) { /* also when the page moves under a mouse that does not */
            R p = reader_page_rect(l);
            float x = (ui.mx - p.x) / rd.zoom, y = (ui.my - p.y) / rd.zoom;
            finger.here = 1;
            if (l->page != finger.page || fabsf(x - finger.x) > 1.5f || fabsf(y - finger.y) > 1.5f) {
                finger.page = l->page;
                finger.x = x, finger.y = y;
                finger.at = GetTickCount64();
                finger.told = 0;
            }
        }
    }    if (!finger.told && finger.page >= 0) {
        if (GetTickCount64() - finger.at > REST) finger.told = 1, InterlockedIncrement(&moment);
        else ui.animating = 1;
    }
}

/* ---- text ---- */

/* The text of a page, or NULL and another try later. Pages that were not on the
 * screen yet are not prepared, and that is only done while they are seen. */
static const PageText *text_of(Share *s, int page) {
    const PageText *t = page >= 0 && page < rd.n && reader_ready(page) ? pagetext_get(rd.doc, page) : NULL;
    if (!t) s->again = 1;
    return t;
}

static void add_text(KBuf *b, const PageText *t, int from, int to) {
    if (from > to) return;
    TextPos a = {t->page, from, 0}, z = {t->page, to, t->runs[to].chars};
    pagetext_copy(t, a, z, b);
}

typedef struct Line { int from, to; float x, y, h; } Line;

static int same_line(const TextRun *a, const TextRun *b) {
    float top = K_MAX(a->y, b->y), bottom = K_MIN(a->y + a->h, b->y + b->h);
    return bottom - top > 0.5f * K_MIN(a->h, b->h) && b->x >= a->x;
}

static Line line_at(const PageText *t, int run) {
    Line l = {run, run, 0, 0, 0};
    while (l.from > 0 && same_line(&t->runs[l.from - 1], &t->runs[l.from])) l.from--;
    while (l.to + 1 < t->n && same_line(&t->runs[l.to], &t->runs[l.to + 1])) l.to++;
    l.x = t->runs[l.from].x, l.y = t->runs[l.from].y;
    for (int i = l.from; i <= l.to; i++) l.h = K_MAX(l.h, t->runs[i].h);
    return l;
}

/* Whether the lower line goes on with the paragraph of the upper one: about the
 * same size, close, and without starting further in. */
static int goes_on(const Line *up, const Line *low, float usual) {
    float step = low->y - up->y, h = K_MIN(up->h, low->h);
    if (step <= 0 || fabsf(up->h - low->h) > 0.3f * h) return 0;
    return step < (usual > 0 ? usual * 1.25f : 2.1f * h) && low->x < up->x + 0.8f * h;
}

static void paragraph(const PageText *t, int run, int *from, int *to) {
    Line hit = line_at(t, run), up = hit, low = hit, l;
    float usual = 0;
    /* what there is from a line to the next: the least of the two around */
    if (hit.from > 0) l = line_at(t, hit.from - 1), usual = hit.y - l.y;
    if (hit.to + 1 < t->n) {
        l = line_at(t, hit.to + 1);
        float step = l.y - hit.y;
        if (step > 0 && (usual <= 0 || step < usual)) usual = step;
    }
    if (usual > 2.1f * hit.h) usual = 0;
    while (up.from > 0) {
        l = line_at(t, up.from - 1);
        if (!goes_on(&l, &up, usual)) break;
        up = l;
    }
    while (low.to + 1 < t->n) {
        l = line_at(t, low.to + 1);
        if (!goes_on(&low, &l, usual)) break;
        low = l;
    }
    *from = up.from, *to = low.to;
}

/* What can be seen of the document without moving. */
static void visible(Share *s, KBuf *b) {
    for (int r = reader_row_at(rd.scroll); r <= reader_last_row() && r < rd.nrows; r++)
        for (int k = 0; k < rd.rows[r].n; k++) {
            const Leaf *l = &rd.leaves[rd.rows[r].first + k];
            const PageText *t = text_of(s, l->page);
            if (!t) return;
            R p = reader_page_rect(l), lr = reader_leaf_rect(l);
            float top = K_MAX(rd.view.y, lr.y), bottom = K_MIN(rd.view.y + rd.view.h, lr.y + lr.h);
            int from = -1, to = -1;
            for (int i = 0; i < t->n; i++) {
                float y = p.y + (t->runs[i].y + t->runs[i].h / 2) * rd.zoom;
                if (y < top || y > bottom) continue;
                if (from < 0) from = i;
                to = i;
            }
            if (from < 0) continue;
            if (b->len) k_buf_str(b, "\n\n");
            add_text(b, t, from, to);
        }
}

/* ---- JSON ---- */

/* As k_json_quote, but the ends of line take two letters and not six: whoever
 * reads this pays for each one. */
void share_quote(KBuf *b, const char *s) {
    k_buf_byte(b, '"');
    for (; *s; s++) {
        u8 c = (u8)*s;
        if (c == '"' || c == '\\') k_buf_byte(b, '\\'), k_buf_byte(b, c);
        else if (c == '\n') k_buf_str(b, "\\n");
        else if (c == '\t') k_buf_str(b, "\\t");
        else if (c < 32) k_buf_fmt(b, "\\u%04x", c);
        else k_buf_byte(b, c);
    }
    k_buf_byte(b, '"');
}

static void key(KBuf *b, const char *name) { k_buf_fmt(b, "%s\"%s\": ", b->len && b->data[b->len - 1] != '{' ? ", " : "", name); }

/* Every field is always there: null is that there is none. */
static void text(KBuf *b, const char *name, const char *value) {
    key(b, name);
    if (value && *value) share_quote(b, value);
    else k_buf_str(b, "null");
}

static void whole(KBuf *b, const char *name, long v) { key(b, name), k_buf_fmt(b, "%ld", v); }
static void tenths(KBuf *b, const char *name, double v) { key(b, name), k_buf_fmt(b, "%.1f", v); }
static void yes(KBuf *b, const char *name, int v) { key(b, name), k_buf_str(b, v ? "true" : "false"); }
static void nothing(KBuf *b, const char *name) { key(b, name), k_buf_str(b, "null"); }

/* Up to where to cut, without breaking a character. */
static size_t cut_at(const char *s, size_t n, size_t most) {
    if (n <= most) return n;
    while (most && ((u8)s[most] & 0xC0) == 0x80) most--;
    return most;
}

/* Takes the text of c. Says in name_cut if it did not fit. */
static void taken(KBuf *b, const char *name, const char *name_cut, KBuf *c, size_t most) {
    char *s = k_buf_cstr(c);
    size_t n = cut_at(s, c->len, most);
    s[n] = 0;
    text(b, name, s);
    if (name_cut) yes(b, name_cut, n < c->len);
    k_buf_free(c);
}

/* Whether that height of a page is inside the window now. */
static int in_sight(int page, float y) {
    double at = reader_locate(page, y) - rd.scroll;
    return reading() && at >= 0 && at <= (double)rd.view.h;
}

static void selection(Share *s, KBuf *b) {
    TextPos a = rd.sel_a, z = rd.sel_b;
    if (!rd.has_selection) {
        nothing(b, "selection");
        return;
    }
    if (textpos_compare(a, z) > 0) a = rd.sel_b, z = rd.sel_a;
    char *chosen = reader_selection();
    KBuf c = {0}, p = {0}, before = {0};
    key(b, "selection");
    k_buf_byte(b, '{');
    whole(b, "page", a.page + 1);
    k_buf_str(&c, chosen);
    k_free(chosen);
    taken(b, "text", "text_cut", &c, SEEN);
    const PageText *t = text_of(s, a.page);
    int seen = 0;
    if (t && t->n && a.run < t->n) {
        int from, to, from2, to2;
        TextPos start = {a.page, 0, 0};
        pagetext_copy(t, start, a, &before);
        seen = in_sight(a.page, t->runs[a.run].y + t->runs[a.run].h / 2);
        paragraph(t, a.run, &from, &to);
        if (z.page == a.page && z.run < t->n) paragraph(t, z.run, &from2, &to2), to = K_MAX(to, to2);
        add_text(&p, t, from, to);
    }
    taken(b, "paragraph", "paragraph_cut", &p, SEEN);
    whole(b, "offset", (long)before.len);
    yes(b, "in_sight", seen);
    k_buf_free(&before);
    k_buf_byte(b, '}');
}

static double percent(float v, float of) { return of > 0 ? (double)K_CLAMP(v / of, 0, 1) * 100 : 0; }

static void pointer(Share *s, KBuf *b) {
    if (finger.page < 0 || finger.page >= rd.n) {
        nothing(b, "pointer");
        return;
    }
    const Page *page = &rd.pages[finger.page];
    KBuf w = {0}, c = {0};
    int exact = 0, from, to;
    key(b, "pointer");
    k_buf_byte(b, '{');
    whole(b, "page", finger.page + 1);
    tenths(b, "left_percent", percent(finger.x, page->w));
    tenths(b, "top_percent", percent(finger.y, page->h));
    yes(b, "in_sight", in_sight(finger.page, finger.y));
    yes(b, "mouse_is_there_now", finger.here);
    whole(b, "seconds_since_moved", (long)((GetTickCount64() - finger.at) / 1000));
    const PageText *t = text_of(s, finger.page);
    if (t && t->n) {
        TextPos p = pagetext_hit(t, finger.x, finger.y, &exact), a, z;
        if (exact) {
            pagetext_word(t, p, &a, &z);
            pagetext_copy(t, a, z, &w);
        }
        paragraph(t, p.run, &from, &to);
        add_text(&c, t, from, to);
    }
    yes(b, "on_text", exact);
    taken(b, "word", NULL, &w, 200);
    taken(b, "paragraph", "paragraph_cut", &c, SEEN);
    k_buf_byte(b, '}');
}

/* What document is open, whatever the view. */
static void document(KBuf *b) {
    key(b, "document");
    if (!rd.doc || !rd.n) {
        k_buf_str(b, "null");
        return;
    }
    char label[64] = "";
    const wchar_t *dot = wcsrchr(rd.path, L'.');
    char *file = k_wide_to_utf8(path_file_name(rd.path)), *ext = k_wide_to_utf8(dot ? dot + 1 : L"");
    const char *section = NULL;
    format_label(ext, label, sizeof(label));
    for (int i = rd.noutline - 1; i >= 0 && !section; i--) { /* the last heading before here */
        const OutlineItem *o = &rd.outline[i];
        if (o->page < rd.page || (o->page == rd.page && reader_locate(o->page, o->y) <= rd.scroll + (double)rd.view.h / 2)) section = o->title;
    }
    double most = rd.total - (double)rd.view.h;
    k_buf_byte(b, '{');
    text(b, "title", rd.title);
    text(b, "author", rd.book ? book_author(rd.book) : NULL);
    text(b, "file", file);
    text(b, "format", label);
    whole(b, "page_count", rd.n);
    yes(b, "pages_are_chapters", rd.reflow);
    whole(b, "current_page", rd.page + 1);
    text(b, "current_section", section);
    tenths(b, "scroll_percent", most > 1 ? K_CLAMP(rd.scroll / most, 0, 1) * 100 : 100);
    k_buf_byte(b, '}');
    k_free(file);
    k_free(ext);
}

/* The reading view, and what is on it. */
static void on_screen(Share *s, KBuf *b) {
    KBuf c = {0};
    int from = 0, to = 0, some = 0, all = 1;
    for (int r = reader_row_at(rd.scroll); r <= reader_last_row() && r < rd.nrows; r++)
        for (int k = 0; k < rd.rows[r].n; k++) {
            int p = rd.leaves[rd.rows[r].first + k].page;
            const PageText *t = text_of(s, p);
            from = from ? K_MIN(from, p + 1) : p + 1, to = K_MAX(to, p + 1);
            all &= t != NULL, some |= t && t->n;
        }
    key(b, "reading");
    k_buf_byte(b, '{');
    whole(b, "first_visible_page", from);
    whole(b, "last_visible_page", to);
    text(b, "text_status", some ? "available" : all ? "none" : "loading");
    if (all) visible(s, &c);
    taken(b, "visible_text", "visible_text_cut", &c, SEEN);
    selection(s, b);
    pointer(s, b);
    k_buf_byte(b, '}');
}

static void look(Share *s) {
    static const char *const names[] = {"library", "reader", "addons", "settings", "file_browser", "extension", "book_details"};
    KBuf *b = &s->text;
    k_buf_byte(b, '{');
    whole(b, "moment", moment);
    if (s->waited) yes(b, "changed", s->waited == 2);
    text(b, "view", names[app_view()]);
    yes(b, "window_minimized", IsIconic(window_handle()));
    text(b, "document_status", !reader_active() ? "none" : rd.doc && rd.n ? "open" : rd.opening ? "opening" : "failed");
    document(b);
    if (reading()) on_screen(s, b);
    else nothing(b, "reading");
    key(b, "library");
    if (app_view() == VIEW_LIBRARY) share_library_look(b);
    else k_buf_str(b, "null");
    k_buf_byte(b, '}');
}

/* ---- the other tools ---- */

void share_refuse(Share *s, const char *code, const char *message) {
    KBuf *b = &s->text;
    b->len = 0;
    k_buf_byte(b, '{');
    text(b, "error", code);
    text(b, "message", message);
    k_buf_byte(b, '}');
    s->error = 1;
    s->part_of = 0;
}

static void still_loading(Share *s) { share_refuse(s, "still_loading", "The page is still being prepared. Call the same tool again in a second or two."); }
static void no_pointer(Share *s) { share_refuse(s, "no_pointer", "The mouse has not been on the page since the document was opened or laid out. Ask the person to place it on what they mean, or call `see` with what=screen."); }

/* The page that was asked for, from 0; -1 if there is no such one. */
static int page_of(Share *s) {
    double p = k_json_num(s->args, "page", 0);
    if (p == 0) return rd.page;
    if (p <= rd.n) return (int)p - 1;
    char t[120];
    snprintf(t, sizeof(t), "There is no page %.0f: the pages of this document go from 1 to %d.", p, rd.n);
    share_refuse(s, "no_such_page", t);
    return -1;
}

static void hold(Share *s, Later what, int page) {
    s->later = what;
    s->page = page;
    s->doc = rd.doc;
    s->epoch = rd.doc->epoch;
    s->paper = reader_paper();
    document_ref(rd.doc);
}

static void read_text(Share *s) {
    const char *what = k_json_str(s->args, "what", "page");
    if (!strcmp(what, "page")) {
        int page = page_of(s);
        if (page >= 0) hold(s, LATER_TEXT, page), s->part_of = page + 1;
        return;
    }
    if (!strcmp(what, "selection")) {
        char *t = rd.has_selection ? reader_selection() : NULL;
        s->part_of = rd.has_selection ? K_MIN(rd.sel_a.page, rd.sel_b.page) + 1 : 0;
        if (t) k_buf_str(&s->text, t);
        else share_refuse(s, "nothing_selected", "No text is selected in the document. If the person says that they mean something, use what=paragraph for what the mouse points at.");
        k_free(t);
    } else if (!strcmp(what, "visible")) {
        if (!reading()) {
            share_refuse(s, "not_reading", "A document is open, but the person is in another view of the app, so none of it is visible. Use what=page.");
            return;
        }
        visible(s, &s->text);
        s->part_of = PART_NO_PAGE;
        if (s->again) still_loading(s);
        else if (!s->text.len) share_refuse(s, "no_text", "What is visible has no text: it is a scanned page or a picture. Call `see` with what=screen.");
    } else {
        int from, to;
        if (finger.page < 0 || finger.page >= rd.n) {
            no_pointer(s);
            return;
        }
        const PageText *t = text_of(s, finger.page);
        if (!t) {
            still_loading(s);
        } else if (!t->n) {
            share_refuse(s, "no_text", "The page under the mouse has no text: it is a scanned page or a picture. Call `see` with what=pointer.");
        } else {
            paragraph(t, pagetext_hit(t, finger.x, finger.y, NULL).run, &from, &to);
            add_text(&s->text, t, from, to);
            s->part_of = finger.page + 1;
        }
    }
}

static void see(Share *s) {
    s->view = k_json_str(s->args, "what", "pointer");
    if (!strcmp(s->view, "screen")) {
        if (IsIconic(window_handle())) {
            share_refuse(s, "window_minimized", "The window is minimized, so there is no screen to see. `see` with what=page and `read_text` still work if a document is open.");
            return;
        }
        s->later = LATER_SCREEN;
        s->mark_x = mouse_x * ui.scale, s->mark_y = mouse_y * ui.scale;
        return;
    }
    if (!rd.doc || !rd.n) {
        share_refuse(s, "no_document", "No document is open. `see` with what=screen shows the window.");
        return;
    }
    int page = finger.page;
    if (!strcmp(s->view, "page")) {
        page = page_of(s);
        if (page < 0) return;
        if (rd.reflow) {
            share_refuse(s, "page_is_chapter", "In this document a page is a whole chapter, too long for one picture. Use what=screen or what=pointer, or `read_text`.");
            return;
        }
    } else if (page < 0 || page >= rd.n) {
        no_pointer(s);
        return;
    }
    const Page *p = &rd.pages[page];
    if (!p->prepared) {
        s->again = 1;
        still_loading(s);
        return;
    }
    hold(s, LATER_PAGE, page);
    s->full_w = s->w = p->w, s->full_h = s->h = p->h;
    if (page == finger.page) s->mark_x = finger.x, s->mark_y = finger.y;
    if (!strcmp(s->view, "pointer")) {
        s->w = K_MIN(620 / rd.zoom, p->w);
        s->h = K_MIN(420 / rd.zoom, p->h);
        s->x = K_CLAMP(finger.x - s->w / 2, 0, p->w - s->w);
        s->y = K_CLAMP(finger.y - s->h / 2, 0, p->h - s->h);
    }
}

#define ENTRIES 300

static void contents(Share *s) {
    KBuf *b = &s->text;
    int from = (int)k_json_num(s->args, "offset", 0), to = K_MIN(from + ENTRIES, rd.noutline);
    if (!rd.noutline) {
        share_refuse(s, "no_contents", "The document has no table of contents. Use `read_text` with the first pages: there may be a printed one.");
        return;
    }
    if (from >= rd.noutline) {
        share_refuse(s, "bad_argument", "`offset` is past the last entry. Use only a `next_offset` that was given.");
        return;
    }
    k_buf_byte(b, '{');
    whole(b, "entry_count", rd.noutline);
    yes(b, "guessed", rd.outline_guessed);
    key(b, "entries");
    k_buf_byte(b, '[');
    for (int i = from; i < to; i++) {
        const OutlineItem *o = &rd.outline[i];
        k_buf_str(b, i > from ? ",\n{" : "\n{");
        whole(b, "level", o->level + 1);
        text(b, "title", o->title);
        whole(b, "page", o->page + 1);
        k_buf_byte(b, '}');
    }
    k_buf_byte(b, ']');
    if (to < rd.noutline) whole(b, "next_offset", to);
    else nothing(b, "next_offset");
    k_buf_byte(b, '}');
}

void share_answer(Share *s) {
    s->mark_x = s->mark_y = -1;
    if (!strcmp(s->tool, "look") || !strcmp(s->tool, "wait_for_change")) look(s);
    else if (!strcmp(s->tool, "library")) share_library_list(s);
    else if (!strcmp(s->tool, "see")) see(s);
    else if (!rd.doc || !rd.n) share_refuse(s, "no_document", "No document is open. `look` tells what the person is doing instead, and `library` what they have.");
    else if (!strcmp(s->tool, "read_text")) read_text(s);
    else contents(s);
}

/* ---- any thread ---- */

/* All that can be passed. In a choice, `words` are separated by spaces. */
static const struct { const char *tool, *name, *words; double least, most; } known[] = {
    {"read_text", "what", " page visible paragraph selection ", 0, 0},
    {"read_text", "page", NULL, 1, 1e9},
    {"read_text", "offset", NULL, 0, 1e9},
    {"see", "what", " pointer screen page ", 0, 0},
    {"see", "page", NULL, 1, 1e9},
    {"contents", "offset", NULL, 0, 1e9},
    {"library", "query", "", 0, 0},
    {"library", "offset", NULL, 0, 1e9},
    {"library", "limit", NULL, 1, 200},
    {"wait_for_change", "since", NULL, 0, 2e9},
    {"wait_for_change", "seconds", NULL, 1, 25},
};

int share_check(Share *s) {
    char t[300];
    for (const KJson *a = s->args ? s->args->child : NULL; a; a = a->next) {
        int k = 0;
        while (k < K_COUNT(known) && (strcmp(known[k].tool, s->tool) || strcmp(known[k].name, a->key))) k++;
        if (k == K_COUNT(known)) {
            snprintf(t, sizeof(t), "`%.40s` has no argument called `%.60s`. Nothing was done.", s->tool, a->key);
        } else if (a->type == K_JSON_NULL) {
            continue;
        } else if (!known[k].words) {
            if (a->type == K_JSON_NUMBER && a->num >= known[k].least && a->num <= known[k].most && a->num == floor(a->num)) continue;
            snprintf(t, sizeof(t), "`%s` has to be a whole number from %.0f to %.0f, without quotes.", a->key, known[k].least, known[k].most);
        } else {
            char w[80];
            snprintf(w, sizeof(w), " %.70s ", a->type == K_JSON_STRING ? a->str : "?");
            if (a->type == K_JSON_STRING && (!*known[k].words || (*a->str && !strchr(a->str, ' ') && strstr(known[k].words, w)))) continue;
            snprintf(t, sizeof(t), *known[k].words ? "`%s` has to be one of these words:%s" : "`%s` has to be a text.%s", a->key, known[k].words);
        }
        share_refuse(s, "bad_argument", t);
        return 0;
    }
    if (k_json_num(s->args, "page", 0) != 0 && strcmp(k_json_str(s->args, "what", strcmp(s->tool, "see") ? "page" : "pointer"), "page")) {
        share_refuse(s, "bad_argument", "`page` only goes with what=page.");
        return 0;
    }
    return 1;
}

/* From the plain text to the answer, with the part that fits. */
static void wrap(Share *s) {
    KBuf all = s->text;
    char *c = k_buf_cstr(&all);
    size_t skip = (size_t)k_json_num(s->args, "offset", 0), n;
    memset(&s->text, 0, sizeof(s->text));
    if (skip && skip >= all.len) {
        share_refuse(s, "bad_argument", "`offset` is past the end of the text. Use only a `next_offset` that was given.");
    } else {
        KBuf *b = &s->text;
        while (skip && ((u8)c[skip] & 0xC0) == 0x80) skip--;
        n = cut_at(c + skip, all.len - skip, PART);
        char was = c[skip + n];
        k_buf_byte(b, '{');
        text(b, "what", k_json_str(s->args, "what", "page"));
        if (s->part_of == PART_NO_PAGE) nothing(b, "page");
        else whole(b, "page", s->part_of);
        c[skip + n] = 0;
        text(b, "text", c + skip);
        c[skip + n] = was;
        whole(b, "offset", (long)skip);
        whole(b, "total_length", (long)all.len);
        if (skip + n < all.len) whole(b, "next_offset", (long)(skip + n));
        else nothing(b, "next_offset");
        k_buf_byte(b, '}');
    }
    k_buf_free(&all);
}

static void caption(Share *s) {
    KBuf *b = &s->text;
    k_buf_byte(b, '{');
    text(b, "what", s->view);
    if (s->later == LATER_PAGE) whole(b, "page", s->page + 1);
    else nothing(b, "page");
    whole(b, "width", s->pw);
    whole(b, "height", s->ph);
    key(b, "ring");
    if (s->ring_x < 0) k_buf_str(b, "null");
    else k_buf_fmt(b, "{\"x\": %d, \"y\": %d}", s->ring_x, s->ring_y);
    key(b, "part_of_page");
    if (s->later == LATER_PAGE)
        k_buf_fmt(b, "{\"left_percent\": %.1f, \"top_percent\": %.1f, \"width_percent\": %.1f, \"height_percent\": %.1f}", percent(s->x, s->full_w), percent(s->y, s->full_h), percent(s->w, s->full_w), percent(s->h, s->full_h));
    else k_buf_str(b, "null");
    k_buf_byte(b, '}');
}

void share_finish(Share *s) {
    if (s->error) return;
    if (s->later == LATER_TEXT) {
        PageText *t = pagetext_load(s->doc, s->page, 0);
        if (t && t->n) add_text(&s->text, t, 0, t->n - 1);
        if (!s->text.len) share_refuse(s, "no_text", "That page has no text: it is blank, scanned or a picture. Call `see` with what=page and the same `page` to look at it.");
        pagetext_free(t);
    } else if (s->later != LATER_NOTHING) {
        if (share_picture(s)) caption(s);
        else share_refuse(s, "picture_failed", "The picture could not be made, maybe because the document was changing. Try once more.");
    }
    if (s->part_of) wrap(s);
}