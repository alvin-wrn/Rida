/* Places that follow the text when it moves: see RidaAnchor. */
#include "views/reader_layers.h"

#include "core/paths.h"
#include "views/reader_state.h"

#include <math.h>
#include <stdio.h>

/* Pages that never change, whatever the reader chooses. */
static int fixed(void) { return !rd.reflow && !rd.doc->f->set_layout; }
/* Pages shared out by us: the number of the page is not enough. */
static int shared_out(void) { return !rd.reflow && rd.doc->f->set_layout; }

/* While the characters before each page are being counted, `chars` holds the
 * layout in which page and index are good. */
static int in_layout(void) { return -2 - reader_layout_epoch(); }

/* ---- characters of the last page asked for ---- */

static struct { u32 layout; int page, n, cap; int *before; } counted; /* before each run, and in all */

static const PageText *text_of(int page) {
    const PageText *t = page >= 0 && page < rd.n && reader_ready(page) ? pagetext_get(rd.doc, page) : NULL;
    if (!t || (counted.before && counted.layout == reader_layout_no() && counted.page == page && counted.n == t->n)) return t;
    if (t->n + 1 > counted.cap) {
        counted.cap = t->n + 1;
        counted.before = k_realloc(counted.before, (size_t)counted.cap * sizeof(int));
    }
    counted.layout = reader_layout_no(), counted.page = page, counted.n = t->n;
    counted.before[0] = 0;
    for (int i = 0; i < t->n; i++) {
        PageText one = {page, &t->runs[i], 1, 1, NULL, 0, 0};
        TextPos end = {page, 1, 0};
        counted.before[i + 1] = counted.before[i] + pagetext_index(&one, end);
    }
    return t;
}

static R character(const PageText *t, int index) {
    int lo = 0, hi = t->n - 1;
    index = K_CLAMP(index, 0, K_MAX(counted.before[t->n] - 1, 0));
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (counted.before[mid] <= index) lo = mid;
        else hi = mid - 1;
    }
    PageText one = {t->page, &t->runs[lo], 1, 1, NULL, 0, 0};
    TextPos p = pagetext_at(&one, index - counted.before[lo], 0);
    return pagetext_rect(&t->runs[lo], p.ch, p.ch + 1);
}

static int index_of(const PageText *t, TextPos p) {
    if (p.run >= t->n) return K_MAX(counted.before[t->n] - 1, 0);
    PageText one = {t->page, &t->runs[p.run], 1, 1, NULL, 0, 0};
    TextPos q = {t->page, 0, p.ch};
    return K_MIN(counted.before[p.run] + pagetext_index(&one, q), K_MAX(counted.before[t->n] - 1, 0));
}

/* ---- making them ---- */

static int plain(int page, float x, float y, RidaAnchor *out) {
    int n;
    const int *starts = shared_out() ? reader_flow_starts(&n) : NULL;
    RidaAnchor a = {page, -1, !shared_out() ? -1 : starts && page < n ? starts[page] : in_layout(), x, y, fixed() ? 0 : rd.pages[page].w};
    *out = a;
    return 1;
}

static int beside(const PageText *t, int index, float x, float y, RidaAnchor *out) {
    int n;
    const int *starts = shared_out() ? reader_flow_starts(&n) : NULL;
    R c = character(t, index);
    RidaAnchor a = {t->page, index, !shared_out() ? -1 : starts && t->page < n ? starts[t->page] + index : in_layout(), x - c.x, y - c.y, c.h};
    *out = a;
    return 1;
}

int reader_anchor_make(int page, float x, float y, RidaAnchor *out) {
    int exact;
    if (!rd.doc || page < 0 || page >= rd.n) return 0;
    if (fixed()) return plain(page, x, y, out);
    const PageText *t = text_of(page);
    if (!t) return 0;
    if (!counted.before[t->n]) return plain(page, x, y, out);
    return beside(t, index_of(t, pagetext_hit(t, x, y, &exact)), x, y, out);
}

int reader_anchor_selection(RidaAnchor *start, RidaAnchor *end) {
    TextPos a = rd.sel_a, b = rd.sel_b;
    if (!rd.doc || !rd.has_selection) return 0;
    if (textpos_compare(a, b) > 0) a = rd.sel_b, b = rd.sel_a;
    for (int i = 0; i < (end ? 2 : 1); i++) {
        TextPos p = i ? b : a;
        RidaAnchor *out = i ? end : start;
        const PageText *t = text_of(p.page);
        if (!t) return 0;
        if (!counted.before[t->n]) return plain(p.page, 0, 0, out);
        int index = index_of(t, p);
        if (i && index > 0 && p.run < t->n) index--; /* the last one, not the next */
        R c = character(t, index);
        float x = i ? c.x + c.w : c.x, y = i ? c.y + c.h : c.y;
        if (fixed()) plain(p.page, x, y, out);
        else beside(t, index, x, y, out);
    }
    return 1;
}

int reader_anchor_view(RidaAnchor *out) {
    if (!rd.doc || !rd.nrows) return 0;
    const Leaf *l = &rd.leaves[rd.rows[reader_row_at(rd.scroll + (rd.paged ? 0 : (double)rd.view.h * 0.1))].first];
    float y = K_CLAMP((float)((rd.scroll - l->y) / (double)rd.zoom) + l->y0, l->y0, l->y1);
    if (!rd.reflow && !rd.paged && l->page != rd.page) y = 0; /* the page that counts as being read */
    return reader_anchor_make(rd.reflow || rd.paged ? l->page : rd.page, 0, y, out);
}

/* ---- finding them ---- */

static int page_of(const int *starts, int n, int at) {
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (starts[mid] <= at) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

int reader_anchor_page(const RidaAnchor *a) {
    int n;
    if (!rd.doc || a->page < 0) return -1;
    if (shared_out() && a->chars >= 0) {
        const int *starts = reader_flow_starts(&n);
        if (!starts) return -1;
        /* a page without text begins where the next one does */
        if (a->index < 0 && a->page < n && starts[a->page] == a->chars) return a->page;
        return page_of(starts, n, a->chars);
    }
    return a->page < rd.n ? a->page : -1;
}

int reader_anchor_find(RidaAnchor *a, RidaPlace *out) {
    int page = reader_anchor_page(a), n;
    if (page < 0) return 0;
    if (shared_out()) {
        const int *starts = reader_flow_starts(&n);
        if (starts && a->chars == in_layout() && page < n) a->chars = starts[page] + K_MAX(a->index, 0);
        else if (starts && a->chars >= 0 && a->index >= 0) a->index = a->chars - starts[page];
        a->page = page;
    }
    RidaPlace p = {page, a->dx, a->dy, 1};
    if (a->index < 0) {
        if (!fixed() && !reader_ready(page)) return 0; /* its size is still a guess */
        if (a->unit > 0 && !fixed()) p.scale = rd.pages[page].w / a->unit;
        p.x *= p.scale, p.y *= p.scale;
        *out = p;
        return 1;
    }
    const PageText *t = text_of(page);
    if (!t) return 0;
    if (counted.before[t->n]) {
        R c = character(t, a->index);
        if (a->unit > 0 && c.h > 0) p.scale = c.h / a->unit;
        p.x = c.x + a->dx * p.scale;
        p.y = c.y + a->dy * p.scale;
    }
    *out = p;
    return 1;
}

void reader_anchor_label(const RidaAnchor *a, char *out, size_t size) {
    RidaAnchor copy = *a;
    RidaPlace p;
    int page = reader_anchor_page(a);
    *out = 0;
    if (page < 0) return;
    if (!rd.reflow) {
        snprintf(out, size, "%d", page + 1);
        return;
    }
    double y = reader_locate(page, reader_anchor_find(&copy, &p) ? p.y : 0);
    double part = rd.paged ? (double)reader_row_at(y) / K_MAX(rd.nrows - 1, 1) : y / K_MAX(rd.total, 1);
    snprintf(out, size, "%d%%", (int)(K_CLAMP(part, 0, 1) * 100 + 0.5));
}

/* ---- going to one ---- */

static struct { wchar_t *path; RidaAnchor a; double since; int on_its_way; } visit;
static struct { int page; float x, y; u32 layout; double at; } flash = {-1, 0, 0, 0, 0};

static void visit_end(void) {
    k_free(visit.path);
    visit.path = NULL;
}

void reader_anchor_visit(const wchar_t *path, const RidaAnchor *a) {
    wchar_t *p = path_dup(path);
    k_free(visit.path);
    visit.path = p;
    visit.a = *a;
    visit.since = 0;
    visit.on_its_way = 0;
}

/* The page is known first, and the exact place once its text has been read. */
void reader_visit_step(void) {
    RidaPlace p;
    if (!visit.path) return;
    if (_wcsicmp(visit.path, rd.doc->path)) {
        if (!rd.opening) visit_end();
        return;
    }
    if (rd.opening || !rd.nrows) return;
    if (!visit.since) visit.since = ui.time;
    int page = reader_anchor_page(&visit.a), late = ui.time - visit.since > 12, moved = visit.on_its_way && (ui.wheel != 0 || ui.nkeys || ui.pressed);
    ui.animating = 1;
    if (late || moved || (page < 0 && !shared_out())) {
        if (late && page < 0) reader_jump(K_CLAMP(visit.a.page, 0, rd.n - 1), 0);
        visit_end();
        return;
    }
    if (page < 0) return;
    if (!visit.on_its_way) reader_jump(page, 0), visit.on_its_way = 1;
    if (!reader_anchor_find(&visit.a, &p)) {
        reader_prepare(page);
        return;
    }
    reader_go_centered(p.page, p.y);
    flash.page = p.page, flash.x = p.x, flash.y = p.y, flash.layout = reader_layout_no(), flash.at = ui.time;
    visit_end();
}

/* A mark beside the place for a moment: on a full page it is hard to see where. */
void reader_flash_draw(const Leaf *l) {
    float age = (float)(ui.time - flash.at);
    if (flash.page != l->page || age > 2 || flash.layout != reader_layout_no()) return;
    R r = reader_page_rect(l);
    float a = K_MIN((2 - age) * 1.2f, 1);
    ui_fill(r_make(r.x + flash.x * rd.zoom - 13, r.y + flash.y * rd.zoom - 3, 5, 28), ui_alpha(theme.accent, a), 2.5f);
    ui.animating = 1;
}
