/* Where each page goes, and the sizes that arrive while reading. */
#include "core/jobs.h"
#include "core/settings.h"
#include "doc/tiles.h"
#include "views/reader_state.h"

#include <math.h>

#define MARGIN 24.0f     /* beside fixed pages */
#define GAP 14.0f        /* between fixed pages */
#define COLUMN_GAP 24.0f /* between columns of text */
#define SHEET_TOP 30.0f  /* above and below the text, page by page */
#define SHEET_BOTTOM 34.0f
#define LOOSE_TOP 46.0f  /* the same, in sheets that scroll */
#define LOOSE_BOTTOM 54.0f
#define LOOSE_WIDTH 860.0f /* at most: beyond that they stop looking like pages */
#define LOOSE_SHAPE 1.4142f
#define PEEK 8.0f        /* of the desk above a sheet one goes to */

static int cuts(void) { return rd.reflow && (style.paged || style.spread || style.sheets); }
static int loose(void) { return rd.reflow && style.sheets && !style.paged; }

u32 reader_paper(void) {
    u32 paper, ink, link;
    style_colors(style.sheet, rd.reflow, &paper, &ink, &link);
    return paper;
}

void reader_layout_params(RidaLayout *l) {
    memset(l, 0, sizeof(*l));
    l->struct_size = sizeof(*l);
    l->width = rd.layout_w;
    l->height = rd.layout_h;
    l->font_scale = rd.font_scale;
    style_layout(l);
}

/* ---- leaves and rows ---- */

static Leaf *leaf(int page, float y0, float y1, float x, double y) {
    Leaf l = {page, rd.nrows, y0, y1, x, y};
    K_PUSH(rd.leaves, rd.nleaves, rd.cleaves, l);
    return &rd.leaves[rd.nleaves - 1];
}

static void row(int first, double y, float w, float h) {
    Row r = {first, rd.nleaves - first, y, h, w};
    K_PUSH(rd.rows, rd.nrows, rd.crows, r);
}

/* Fixed pages, alone or in pairs. */
static void measure_pages(void) {
    double y = rd.paged ? 0 : 16;
    for (int i = 0; i < rd.n;) {
        const Page *p = &rd.pages[i];
        int cover = style.spread == SPREAD_COVER && i == 0;
        int two = style.spread && !cover && i + 1 < rd.n && p->w < p->h * 1.2f && p[1].w < p[1].h * 1.2f;
        float w = p->w * rd.zoom, h = p->h * rd.zoom, w2 = two ? p[1].w * rd.zoom : 0, h2 = two ? p[1].h * rd.zoom : 0;
        float width = two ? w + 4 + w2 : w, height = K_MAX(h, h2), full = rd.paged ? K_MAX(height + 24, rd.view.h) : height;
        double top = y + (double)(full - height) / 2;
        float x = -width / 2;
        int first = rd.nleaves;
        rd.pages[i].leaf = first;
        leaf(i, 0, p->h, x, top + (double)(height - h) / 2);
        if (two) {
            rd.pages[i + 1].leaf = rd.nleaves;
            leaf(i + 1, 0, p[1].h, x + w + 4, top + (double)(height - h2) / 2);
        }
        row(first, y, width, full);
        y += (double)(full + (rd.paged ? 0 : GAP));
        i += 1 + two;
    }
    rd.total = y + (rd.paged ? 0 : 60);
}

/* Chapters cut in slices between lines: as tall as the window, or as a sheet. */
static void measure_slices(void) {
    int columns = style.spread ? 2 : 1;
    float tall = rd.sheets ? K_MAX(rd.layout_h, 120) : K_MAX(rd.view.h - SHEET_TOP - SHEET_BOTTOM, 120);
    float above = rd.sheets ? LOOSE_TOP : SHEET_TOP, full = rd.sheets ? above + tall + LOOSE_BOTTOM : rd.view.h;
    float between = rd.sheets ? 4 : COLUMN_GAP;
    double y = rd.sheets ? 16 : 0;
    for (int i = 0; i < rd.n; i++) {
        Page *p = &rd.pages[i];
        float at = 0, x0 = columns == 2 ? -p->w - between / 2 : -p->w / 2;
        int column = 0, first = rd.nleaves;
        p->leaf = rd.nleaves;
        do {
            float cut = at + tall;
            if (cut >= p->h) {
                cut = p->h;
            } else if (p->blank) {
                for (int k = (int)(cut * 2), low = (int)((at + tall * 0.4f) * 2); k > low; k--)
                    if (k < p->nblank && p->blank[k]) {
                        int top = k; /* half way to the line above: what is marked in the next one stays out */
                        while (top > low && p->blank[top - 1]) top--;
                        cut = (float)((k + top) / 2) / 2;
                        break;
                    }
            }
            leaf(i, at, cut, x0 + (float)column * (p->w + between), y + (double)above);
            at = cut;
            while (p->blank && at < p->h && (int)(at * 2) < p->nblank && p->blank[(int)(at * 2)]) at += 0.5f;
            if (++column == columns || at >= p->h - 1) {
                int alone = rd.sheets && column < columns;
                if (alone) rd.leaves[first].x = -p->w / 2;
                row(first, y, (float)(alone ? 1 : columns) * p->w, full);
                y += (double)(full + (rd.sheets ? GAP : 0));
                first = rd.nleaves;
                column = 0;
            }
        } while (at < p->h - 1 && rd.nleaves < 400000);
    }
    rd.total = y + (rd.sheets ? 60 : 0);
}

void reader_measure(void) {
    rd.nleaves = rd.nrows = 0;
    rd.sheets = loose();
    rd.paged = style.paged || (rd.reflow && style.spread && !rd.sheets);
    if (!rd.reflow) {
        measure_pages();
    } else if (rd.paged || rd.sheets) {
        measure_slices();
    } else {
        double y = 0;
        for (int i = 0; i < rd.n; i++) {
            float w = rd.pages[i].w * rd.zoom, h = rd.pages[i].h * rd.zoom;
            rd.pages[i].leaf = rd.nleaves;
            leaf(i, 0, rd.pages[i].h, -w / 2, y);
            row(rd.nleaves - 1, y, w, h);
            y += (double)h;
        }
        rd.total = y;
    }
}

int reader_row_at(double y) {
    int lo = 0, hi = rd.nrows - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (rd.rows[mid].y <= y) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

int reader_last_row(void) {
    int r = reader_row_at(rd.scroll);
    if (rd.paged) return r;
    while (r + 1 < rd.nrows && rd.rows[r + 1].y < rd.scroll + (double)rd.view.h) r++;
    return r;
}

R reader_page_rect(const Leaf *l) {
    const Page *p = &rd.pages[l->page];
    float w = p->w * rd.zoom, wide = rd.rows[l->row].w, x = rd.view.x + rd.view.w / 2 + l->x;
    if (wide > rd.view.w) x = rd.view.x + MARGIN / 2 + l->x + wide / 2 - rd.scroll_x;
    return r_make(x, rd.view.y + (float)(l->y - rd.scroll) - l->y0 * rd.zoom, w, p->h * rd.zoom);
}

R reader_leaf_rect(const Leaf *l) {
    R r = reader_page_rect(l);
    return r_make(r.x, r.y + l->y0 * rd.zoom, r.w, (l->y1 - l->y0) * rd.zoom);
}

R reader_sheet_rect(const Leaf *l) {
    R r = reader_leaf_rect(l);
    const Row *w = &rd.rows[l->row];
    return rd.sheets ? r_make(r.x, rd.view.y + (float)(w->y - rd.scroll), r.w, w->h) : r;
}

static const Leaf *leaf_with(int page, float y) {
    int i = rd.pages[K_CLAMP(page, 0, rd.n - 1)].leaf;
    while (i + 1 < rd.nleaves && rd.leaves[i + 1].page == page && y >= rd.leaves[i + 1].y0) i++;
    return &rd.leaves[i];
}

double reader_locate(int page, float y) {
    if (!rd.nleaves) return 0;
    const Leaf *l = leaf_with(page, y);
    const Row *r = &rd.rows[l->row];
    if (rd.paged && r->h <= rd.view.h + 1) return r->y;
    return l->y + (double)((y - l->y0) * rd.zoom);
}

/* page_count and page_info are promised to be immediate, so this is fine on
 * the UI thread even for thousands of pages. */
void reader_sizes_from_plugin(void) {
    Document *d = rd.doc;
    if (!TryAcquireSRWLockShared(&d->lock)) return;
    int n = d->f->page_count(d->d);
    if (n != rd.n) {
        for (int i = n; i < rd.n; i++) k_free(rd.pages[i].blank);
        rd.pages = k_realloc(rd.pages, (size_t)(n + 1) * sizeof(Page));
        if (n > rd.n) memset(rd.pages + rd.n, 0, (size_t)(n - rd.n) * sizeof(Page));
        rd.n = n;
    }
    for (int i = 0; i < n; i++) {
        RidaPageInfo p = {0, 0, 0};
        d->f->page_info(d->d, i, &p);
        rd.pages[i].w = p.width > 1 ? p.width : 600;
        rd.pages[i].h = p.height > 1 ? p.height : 800;
        if (!(p.flags & RIDA_PAGE_ESTIMATED)) rd.pages[i].prepared = 1;
    }
    ReleaseSRWLockShared(&d->lock);
}

void reader_anchor_save(void) {
    if (!rd.nrows) return;
    const Row *r = &rd.rows[reader_row_at(rd.scroll)];
    const Leaf *l = &rd.leaves[r->first];
    float y = l->y0;
    rd.anchor_rest = 0;
    if (rd.sheets) {
        /* a margin or a gap is no place of the text: the nearest one, and how far it is */
        float in = (float)(rd.scroll - l->y), tall = (l->y1 - l->y0) * rd.zoom, inside;
        if (in > tall - 1 && r + 1 < rd.rows + rd.nrows) l = &rd.leaves[r[1].first], in = 0;
        inside = l->y0 > 0 ? 0.25f : 0; /* clear of rounding, which would give the sheet before */
        y = l->y0 + K_CLAMP(in, inside, K_MAX(tall - 0.25f, inside)) / rd.zoom;
        rd.anchor_rest = rd.scroll - reader_locate(l->page, y);
    } else if (!rd.paged || r->h > rd.view.h + 1) y += (float)((rd.scroll - l->y) / (double)rd.zoom);
    rd.anchor_page = l->page;
    rd.anchor_offset = y / K_MAX(rd.pages[l->page].h, 1);
}

void reader_anchor_restore(void) {
    if (!rd.nrows) return;
    int p = K_CLAMP(rd.anchor_page, 0, rd.n - 1);
    double moving = rd.paged ? 0 : rd.target - rd.scroll; /* do not kill a scroll in progress */
    rd.scroll = K_MAX(reader_locate(p, rd.anchor_offset * rd.pages[p].h) + (rd.sheets ? rd.anchor_rest : 0), 0);
    rd.target = rd.scroll + moving;
}

/* ---- moving ---- */

static void go(int page, float y, float part, int centered) {
    if (!rd.nrows) return;
    page = K_CLAMP(page, 0, rd.n - 1);
    if (part >= 0) y = part * rd.pages[page].h;
    double t = reader_locate(page, y);
    const Leaf *l = leaf_with(page, y);
    if (rd.sheets && !centered && y < l->y0 + 1) t = rd.rows[l->row].y - (double)PEEK; /* the whole sheet, not only its text */
    else if (!rd.paged) t -= centered ? (double)rd.view.h / 3 : rd.reflow || y > 0 ? 0 : 8;
    rd.target = K_MAX(t, 0);
    /* far jumps are instant: nobody wants to see 300 pages fly by */
    if (rd.paged || fabs(rd.target - rd.scroll) > (double)rd.view.h * 2.5) rd.scroll = rd.target;
    rd.goal_page = -1;
    if (!reader_ready(page)) {
        rd.goal_page = page;
        rd.goal_y = y;
        rd.goal_part = part;
        rd.goal_centered = centered;
        reader_prepare(page);
    }
    ui_redraw();
}

void reader_go(int page, float y) { go(page, y, -1, 0); }
void reader_go_centered(int page, float y) { go(page, y, -1, 1); }
void reader_go_part(int page, float part) {
    go(page, 0, part, 0);
    rd.scroll = rd.target;
}

void reader_turn(int n) {
    if (!rd.nrows) return;
    rd.goal_page = -1;
    rd.scroll = rd.target = rd.rows[K_CLAMP(reader_row_at(rd.scroll) + n, 0, rd.nrows - 1)].y;
    rd.scroll_x = 0;
    ui_redraw();
}

void reader_place(int *now, int *total) {
    if (!rd.reflow) *now = rd.page + 1, *total = rd.n;
    else if (rd.paged) *now = reader_row_at(rd.scroll) + 1, *total = rd.nrows;
    else if (rd.sheets) {
        *total = K_MAX(rd.nrows, 1);
        *now = rd.scroll + (double)rd.view.h >= rd.total - 1 ? *total : reader_row_at(rd.scroll + (double)rd.view.h * 0.4) + 1;
    } else {
        double h = K_MAX((double)rd.view.h, 100);
        *total = K_MAX((int)ceil(rd.total / h), 1);
        *now = K_CLAMP((int)(rd.scroll / h + 0.5) + 1, 1, *total);
        if (rd.scroll + h >= rd.total - 1) *now = *total;
    }
}

void reader_go_place(int place) {
    if (!rd.reflow) reader_go(place - 1, 0);
    else if (rd.paged) reader_turn(place - 1 - reader_row_at(rd.scroll));
    else if (rd.sheets && rd.nrows) rd.goal_page = -1, rd.scroll = rd.target = K_MAX(rd.rows[K_CLAMP(place - 1, 0, rd.nrows - 1)].y - (double)PEEK, 0);
    else rd.goal_page = -1, rd.scroll = rd.target = K_CLAMP((double)(place - 1) * (double)rd.view.h, 0, K_MAX(rd.total - (double)rd.view.h, 0));
    ui_redraw();
}

/* ---- preparing pages ---- */

int reader_ready(int page) {
    const Page *p = &rd.pages[page];
    return p->prepared && (!cuts() || p->blank);
}

typedef struct Prepare { Document *d; LONG epoch; int page, cuts; u8 *blank; int nblank; } Prepare;

/* Draws the chapter small and notes which rows are of a single colour. It works
 * the same for text, pictures and tables. */
static void find_blanks(Prepare *p) {
    RidaPageInfo i = {0, 0, 0};
    p->d->f->page_info(p->d->d, p->page, &i);
    int w = K_MAX((int)(i.width / 2), 1), h = (int)(i.height / 2), strip = 512;
    p->nblank = K_MAX((int)(i.height * 2), 1);
    p->blank = k_alloc((size_t)p->nblank);
    u32 *px = k_try_alloc((size_t)w * (size_t)strip * 4);
    for (int y = 0; px && y < h && p->epoch == p->d->epoch; y += strip) {
        int n = K_MIN(strip, h - y);
        for (int k = 0; k < w * n; k++) px[k] = 0xFFFFFFFF;
        RidaTile t = {0.5f, 0, y, w, n, px, w, NULL};
        if (p->d->f->render(p->d->d, p->page, &t) != RIDA_OK) break;
        for (int r = 0; r < n; r++) {
            const u32 *q = px + r * w;
            int same = 1;
            for (int x = 1; x < w && same; x++) same = q[x] == q[0];
            /* one drawn row is two units, four entries */
            for (int k = 0; k < 4 && (y + r) * 4 + k < p->nblank; k++) p->blank[(y + r) * 4 + k] = (u8)same;
        }
    }
    k_free(px);
}

static void prepare_work(void *arg) {
    Prepare *p = arg;
    AcquireSRWLockShared(&p->d->lock);
    if (p->epoch == p->d->epoch) {
        if (p->d->f->prepare_page) p->d->f->prepare_page(p->d->d, p->page);
        if (p->cuts) find_blanks(p);
    }
    ReleaseSRWLockShared(&p->d->lock);
}

static void prepare_done(void *arg) {
    Prepare *p = arg;
    if (p->d == rd.doc && p->epoch == rd.doc->epoch && p->page < rd.n) {
        Page *g = &rd.pages[p->page];
        g->preparing = 0;
        g->prepared = 1; /* even if it failed: never ask twice */
        reader_anchor_save();
        if (p->blank) {
            k_free(g->blank);
            g->blank = p->blank;
            g->nblank = p->nblank;
            p->blank = NULL;
        }
        reader_sizes_from_plugin();
        reader_measure();
        reader_anchor_restore();
        if (rd.goal_page >= 0) go(rd.goal_page, rd.goal_y, rd.goal_part, rd.goal_centered);
    }
    k_free(p->blank);
    document_unref(p->d);
    k_free(p);
}

void reader_prepare(int page) {
    if (page < 0 || page >= rd.n || reader_ready(page) || rd.pages[page].preparing) return;
    int cut = cuts();
    if (!rd.doc->f->prepare_page && !cut) {
        rd.pages[page].prepared = 1;
        return;
    }
    rd.pages[page].preparing = 1;
    Prepare *p = k_alloc(sizeof(*p));
    document_ref(rd.doc);
    p->d = rd.doc;
    p->epoch = rd.doc->epoch;
    p->page = page;
    p->cuts = cut;
    job_run(JOB_NOW, prepare_work, prepare_done, p);
}

/* ---- zoom ---- */

void reader_fit(void) {
    if (rd.reflow || !rd.nrows || rd.view.w < 50 || rd.fit == FIT_NONE) return;
    const Row *r = &rd.rows[rd.leaves[rd.pages[K_CLAMP(rd.page, 0, rd.n - 1)].leaf].row];
    float w = 0, h = 1;
    for (int i = r->first; i < r->first + r->n; i++) w += rd.pages[rd.leaves[i].page].w, h = K_MAX(h, rd.pages[rd.leaves[i].page].h);
    float z = (rd.view.w - MARGIN * 2 - 4) / K_MAX(w, 1);
    if (rd.fit == FIT_PAGE) z = K_MIN(z, (rd.view.h - 24) / h);
    else z = K_MIN(z, 1.9f); /* on a wide screen full width is too much */
    z = K_CLAMP(z, 0.1f, 8);
    if (fabsf(z - rd.zoom) < 0.0005f) return;
    reader_anchor_save();
    rd.zoom = z;
    reader_measure();
    if (rd.nrows) reader_go_part(rd.anchor_page, rd.anchor_offset);
}

void reader_zoom(float factor, float at_y) {
    if (!rd.doc || !rd.nrows) return;
    if (rd.reflow) {
        rd.font_scale = K_CLAMP(roundf(rd.font_scale * (factor > 1 ? 1.1f : 1 / 1.1f) * 100) / 100, 0.5f, 4);
        if (fabsf(rd.font_scale - 1) < 0.04f) rd.font_scale = 1;
        setting_set_num("font_scale", (double)rd.font_scale);
        rd.relayout_at = ui.time + 0.15;
        return;
    }
    float z = K_CLAMP(rd.zoom * factor, 0.1f, 8), at = at_y - rd.view.y;
    const Leaf *l = &rd.leaves[rd.rows[reader_row_at(rd.scroll + (double)at)].first];
    int page = l->page;
    float in = (float)((rd.scroll + (double)at - l->y) / (double)rd.zoom); /* what is below the pointer stays there */
    float middle = (rd.scroll_x + rd.view.w / 2) / rd.zoom;
    rd.fit = FIT_NONE;
    rd.zoom = z;
    reader_measure();
    rd.scroll = K_MAX(rd.leaves[rd.pages[page].leaf].y + (double)(in * z - at), 0);
    rd.target = rd.scroll;
    rd.scroll_x = K_MAX(middle * z - rd.view.w / 2, 0);
}

/* ---- new layouts of reflowable documents ---- */

typedef struct Relayout { Document *d; RidaLayout l; char font[80]; } Relayout;

static void relayout_work(void *arg) {
    Relayout *r = arg;
    InterlockedIncrement(&r->d->epoch); /* running renders finish soon, their result is dropped */
    AcquireSRWLockExclusive(&r->d->lock);
    if (r->d->f->set_layout) r->d->f->set_layout(r->d->d, &r->l);
    ReleaseSRWLockExclusive(&r->d->lock);
}

static void relayout_done(void *arg) {
    Relayout *r = arg;
    if (r->d == rd.doc) {
        rd.relayout = 0;
        if (!rd.relayout_at) { /* otherwise another one follows: keep the first anchor */
            for (int i = 0; i < rd.n; i++) {
                rd.pages[i].prepared = rd.pages[i].preparing = 0;
                k_free(rd.pages[i].blank);
                rd.pages[i].blank = NULL;
            }
            tiles_clear();
            pagetext_clear();
            reader_select_none();
            reader_sizes_from_plugin();
            reader_measure();
            if (rd.goal_page >= 0) go(rd.goal_page, rd.goal_y, rd.goal_part, rd.goal_centered);
            else reader_go_part(rd.anchor_page, rd.anchor_offset);
            reader_flow_check(rd.anchor_page, rd.anchor_offset);
            reader_outline_reload();
            if (rd.find_open && rd.find[0]) rd.find_at = ui.time;
        }
    }
    document_unref(r->d);
    k_free(r);
}

void reader_layout_size(float view_w, float view_h, float *w, float *h) {
    *w = K_CLAMP(floorf(view_w), 320, 1100), *h = view_h;
    if (style.sheets && !style.paged) {
        *w = style.spread ? K_CLAMP(floorf((view_w - MARGIN * 2 - 4) / 2), 220, LOOSE_WIDTH) : K_CLAMP(floorf(view_w - MARGIN * 2), 280, LOOSE_WIDTH);
        *h = floorf(*w * LOOSE_SHAPE) - LOOSE_TOP - LOOSE_BOTTOM;
        return;
    }
    if (style.spread) *w = K_CLAMP(floorf((view_w - COLUMN_GAP) / 2), 220, 900);
    if (style.paged || style.spread) *h = K_MAX(*h - SHEET_TOP - SHEET_BOTTOM, 120); /* no picture is taller than the sheet */
}

void reader_check_layout(void) {
    float w, h;
    reader_layout_size(rd.view.w, rd.view.h, &w, &h);
    if (rd.relayout) return;
    int taller = fabsf(h - rd.layout_h) > 1 && cuts();
    if (rd.reflow && (w != rd.layout_w || taller) && !rd.relayout_at) rd.relayout_at = ui.time + 0.2; /* wait for the resize to settle */
    if (!rd.relayout_at) return;
    if (ui.time < rd.relayout_at) {
        ui.animating = 1;
        return;
    }
    rd.relayout_at = 0;
    rd.layout_w = w;
    rd.layout_h = h;
    rd.relayout = 1;
    reader_anchor_save();
    Relayout *r = k_alloc(sizeof(*r));
    document_ref(rd.doc);
    r->d = rd.doc;
    reader_layout_params(&r->l);
    k_strlcpy(r->font, style.font, sizeof(r->font)); /* the job outlives a change of mind */
    r->l.font_family = r->font[0] ? r->font : NULL;
    job_run(JOB_NOW, relayout_work, relayout_done, r);
}

void reader_style_changed(int typography) {
    style_save();
    if (!rd.doc) return;
    if (rd.doc->f->set_layout && typography) rd.relayout_at = ui.time + 0.12;

    if (!rd.reflow) tiles_clear();
    /* the arrangement may have changed: same place, new rows */
    reader_anchor_save();
    reader_measure();
    reader_anchor_restore();
    rd.target = rd.scroll;
}
