/* Opening documents and putting the reading view together. */
#include "views/reader.h"

#include "addons/addons.h"
#include "addons/extensions.h"
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "doc/headings.h"
#include "doc/tiles.h"
#include "library/library.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

#define SIDE 300.0f
#define IDLE 180.0 /* seconds without touching anything that still count as reading */

Reader rd = {.goal_page = -1, .editing = -1};

/* ---- opening ---- */

typedef struct Open {
    wchar_t *path;
    char password[128];
    RidaLayout layout;
    u32 serial;
    int reload;
    Document *d;
    int status;
    OutlineItem *outline;
    int noutline, coutline, guessed;
    char title[300];
} Open;

static volatile LONG closing; /* stops slow work on the document being left */

static int on_outline(void *u, const RidaOutlineItem *i) {
    Open *o = u;
    OutlineItem x = {k_strdup(i->title ? i->title : ""), i->level, i->page, i->y};
    K_PUSH(o->outline, o->noutline, o->coutline, x);
    return o->noutline < 20000;
}

static void open_work(void *arg) {
    Open *o = arg;
    LARGE_INTEGER a, b, f;
    QueryPerformanceCounter(&a);
    o->d = document_open(o->path, o->password[0] ? o->password : NULL, &o->layout, &o->status);
    QueryPerformanceCounter(&b);
    QueryPerformanceFrequency(&f);
    app_log("open: status %d in %.1f ms", o->status, (double)(b.QuadPart - a.QuadPart) * 1000 / (double)f.QuadPart);
    if (o->d && o->d->f->metadata) o->d->f->metadata(o->d->d, "title", o->title, sizeof(o->title));
}

/* The outline may need reading far into the file, so the first page does not
 * wait for it. */
static void outline_work(void *arg) {
    Open *o = arg;
    AcquireSRWLockShared(&o->d->lock);
    if (o->d->f->outline) o->d->f->outline(o->d->d, on_outline, o);
    ReleaseSRWLockShared(&o->d->lock);
}

static void free_outline(OutlineItem *v, int n) {
    for (int i = 0; i < n; i++) k_free(v[i].title);
    k_free(v);
}

static void outline_end(Open *o) {
    if (o->d == rd.doc && o->noutline) {
        free_outline(rd.outline, rd.noutline);
        rd.outline = o->outline;
        rd.noutline = o->noutline;
        rd.outline_guessed = o->guessed;
    } else {
        free_outline(o->outline, o->noutline);
    }
    document_unref(o->d);
    k_free(o->path);
    k_free(o);
}

static void guess_work(void *arg) {
    Open *o = arg;
    Heading *h;
    int n = headings_find(o->d, &h, &closing);
    for (int i = 0; i < n; i++) {
        OutlineItem x = {h[i].title, h[i].level, h[i].page, h[i].y};
        K_PUSH(o->outline, o->noutline, o->coutline, x);
    }
    k_free(h);
    o->guessed = 1;
}

static void guess_done(void *arg) { outline_end(arg); }

static void outline_done(void *arg) {
    Open *o = arg;
    if (o->noutline || o->d != rd.doc) outline_end(o);
    else job_run(JOB_LATER, guess_work, guess_done, o);
}

void reader_outline_reload(void) {
    Open *o = k_alloc(sizeof(*o));
    document_ref(rd.doc);
    o->d = rd.doc;
    job_run(JOB_SOON, outline_work, outline_done, o);
}

static void event(RidaEventType type) {
    RidaEvent e;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.type = type;
    e.path = rd.path;
    e.title = rd.title;
    e.page = rd.page;
    e.page_count = rd.n;
    extensions_emit(&e);
}

static void remember(void) {
    Book *b = rd.book;
    if (!rd.doc || !rd.nrows || !b) return;
    b->pages = rd.n;
    if (!style.remember) return;
    if (rd.goal_page >= 0) { /* still on its way there */
        rd.anchor_page = rd.goal_page;
        rd.anchor_offset = rd.goal_part >= 0 ? rd.goal_part : rd.goal_y / K_MAX(rd.pages[rd.goal_page].h, 1);
    } else {
        reader_anchor_save();
    }
    b->page = rd.anchor_page;
    b->offset = rd.anchor_offset;
    b->zoom = rd.fit == FIT_NONE ? rd.zoom : -(float)rd.fit;
    if (rd.paged) b->progress = (float)(reader_row_at(rd.scroll) + 1) / (float)rd.nrows;
    else b->progress = (float)K_CLAMP((rd.scroll + (double)rd.view.h) / K_MAX(rd.total, 1), 0, 1);
    int last = reader_last_row();
    /* reaching the end counts as finishing it, but only after some reading */
    if (last == rd.nrows - 1 && b->progress > 0.985f && reader_ready(rd.n - 1)) {
        b->progress = 1;
        if (!b->finished && b->seconds > 120 && rd.nrows > 3) b->finished = time_now();
    }
    books_changed();
}

static void let_go(void) {
    if (!rd.doc) return;
    remember();
    talk_follow(NULL);
    reader_layers_leave();
    event(RIDA_EVENT_DOCUMENT_CLOSED);
    InterlockedExchange(&closing, 1);
    reader_read_aloud(0);
    search_stop();
    reader_select_none();
    tiles_clear();
    pagetext_clear();
    document_release_later(rd.doc);
    rd.doc = NULL;
    rd.book = NULL;
    rd.editing = -1;
    free_outline(rd.outline, rd.noutline);
    rd.outline = NULL;
    rd.noutline = 0;
    for (int i = 0; i < rd.n; i++) k_free(rd.pages[i].blank);
    k_free(rd.pages);
    rd.pages = NULL;
    rd.n = rd.nleaves = rd.nrows = 0;
}

static void open_done(void *arg) {
    Open *o = arg;
    if (o->serial != rd.serial) { /* another file was opened meanwhile */
        document_release_later(o->d);
        k_free(o->path);
        k_free(o);
        return;
    }
    rd.opening = 0;
    if (!o->d && o->reload && rd.doc) { /* half written, perhaps: keep showing what we had */
        k_free(o->path);
        k_free(o);
        return;
    }
    let_go();
    rd.status = o->status;
    if (!o->d) {
        Book *gone = o->status == RIDA_ERR_IO ? book_find(o->path) : NULL;
        if (gone) gone->missing = 1, books_changed();
        k_free(o->path);
        k_free(o);
        return;
    }
    Document *d = rd.doc = o->d;
    InterlockedExchange(&closing, 0);
    Book *b = rd.book = book_get(d->path);
    b->missing = b->deleted = 0;
    b->trashed = 0; /* what is being read is not to be thrown away */
    b->size = d->size;
    b->modified = d->modified;
    if (!o->reload) b->times++;
    b->opened = time_now();
    books_changed();
    talk_follow(d->path);
    rd.reflow = (d->f->flags & RIDA_FORMAT_REFLOW) != 0;
    rd.scroll = rd.target = 0;
    rd.scroll_x = 0;
    rd.page = 0;
    rd.zoom = 1;
    rd.fit = style.paged || style.spread ? FIT_PAGE : FIT_WIDTH;
    rd.relayout = 0;
    rd.relayout_at = 0;
    rd.goal_page = -1;
    rd.panel_scroll.y = rd.panel_scroll.target = 0;
    rd.active_at = rd.shown_at = ui.time;
    pagetext_clear();
    reader_sizes_from_plugin();
    rd.anchor_page = 0;
    rd.anchor_offset = 0;
    if ((style.remember || o->reload) && b->zoom != 0) {
        rd.anchor_page = K_CLAMP(b->page, 0, K_MAX(rd.n - 1, 0));
        rd.anchor_offset = b->offset;
        if (!rd.reflow && b->zoom > 0) rd.fit = FIT_NONE, rd.zoom = K_CLAMP(b->zoom, 0.1f, 8);
        else if (!rd.reflow && b->zoom < 0) rd.fit = b->zoom == -(float)FIT_PAGE ? FIT_PAGE : FIT_WIDTH;
    }
    rd.page = rd.anchor_page;
    reader_measure();
    if (rd.nrows && (rd.anchor_page || rd.anchor_offset > 0)) reader_go_part(rd.anchor_page, rd.anchor_offset);
    /* unclamped: the number of pages may still be a guess */
    if ((style.remember || o->reload) && b->zoom != 0) reader_flow_check(b->page, b->offset);
    else reader_flow_check(0, 0);
    if (o->title[0]) {
        b->file_stamp = b->file_stamp ? b->file_stamp : book_stamp(b);
        if (!b->file_title) book_set(&b->file_title, o->title);
    }
    book_title(b, rd.title, sizeof(rd.title));
    library_watch_document(d->path);
    window_title(rd.title);
    event(o->reload ? RIDA_EVENT_DOCUMENT_CHANGED : RIDA_EVENT_DOCUMENT_OPENED);
    if (o->reload) ui_toast(T(DOCUMENT_CHANGED));
    document_ref(d);
    job_run(JOB_SOON, outline_work, outline_done, o);
}

static void start(const wchar_t *path, int reload) {
    Open *o = k_alloc(sizeof(*o));
    o->path = path_dup(path);
    o->serial = ++rd.serial;
    o->reload = reload;
    k_strlcpy(o->password, rd.password, sizeof(o->password));
    rd.font_scale = (float)setting_num("font_scale", 1);
    if (!rd.layout_w) reader_layout_size(ui.w, K_MAX(ui.h - 44, 300), &rd.layout_w, &rd.layout_h);
    /* the first document is measured before the reader is ever drawn */
    if (rd.view.h < 1) rd.view = r_make(0, 44, ui.w, K_MAX(ui.h - 44, 300));
    reader_layout_params(&o->layout);
    rd.opening = 1;
    rd.opening_since = ui.time;
    job_run(JOB_NOW, open_work, open_done, o);
}

void reader_open(const wchar_t *path) {
    wchar_t *p = path_dup(path); /* it may be rd.path itself */
    k_free(rd.path);
    rd.path = p;
    rd.password[0] = 0;
    rd.status = RIDA_OK;
    Book *b = book_find(p);
    if (b) {
        book_title(b, rd.title, sizeof(rd.title));
    } else {
        char *u = k_wide_to_utf8(path_file_name(p));
        k_strlcpy(rd.title, u, sizeof(rd.title));
        k_free(u);
    }
    start(p, 0);
}

void reader_close(void) {
    rd.serial++;
    let_go();
    k_free(rd.path);
    rd.path = NULL;
    rd.title[0] = 0;
    rd.opening = 0;
    rd.gone = 0;
    rd.look_again = 0;
    rd.status = RIDA_OK;
    library_watch_document(NULL);
}

void reader_path_changed(const wchar_t *from, const wchar_t *to) {
    talk_moved(from, to);
    if (rd.path && !_wcsicmp(rd.path, from)) reader_open(to);
}

/* ---- changes on disk ---- */

typedef struct Check { wchar_t *path; u64 size, modified; int exists; } Check;

static void check_work(void *arg) {
    Check *c = arg;
    c->exists = document_file_stamp(c->path, &c->size, &c->modified);
}

/* A file that is not there may have been moved: the library finds it again in a
 * moment. Only one still missing at the second look is worth a message. */
static void check_done(void *arg) {
    Check *c = arg;
    if (rd.doc && !rd.opening && !wcscmp(rd.doc->path, c->path)) {
        if (!c->exists) {
            if (!rd.gone) rd.look_again = ui.time + 2;
            else if (rd.gone == 1) ui_toast(T(DOCUMENT_GONE));
            rd.gone = K_MIN(rd.gone + 1, 2);
            ui_redraw();
        } else if (c->size && (c->size != rd.doc->size || c->modified != rd.doc->modified)) {
            rd.gone = 0;
            start(c->path, 1);
        } else {
            rd.gone = 0;
        }
    }
    k_free(c->path);
    k_free(c);
}

void reader_check_file(void) {
    if (!rd.doc) return;
    Check *c = k_alloc(sizeof(*c));
    c->path = path_dup(rd.doc->path);
    job_run(JOB_SOON, check_work, check_done, c);
}

/* ---- queries ---- */

int reader_active(void) { return rd.path != NULL; }
const char *reader_title(void) { return rd.path ? rd.title : ""; }
const wchar_t *reader_path(void) { return rd.doc ? rd.doc->path : NULL; }
int reader_page(void) { return rd.page; }
int reader_page_count(void) { return rd.doc ? rd.n : 0; }

void reader_show_panel(const char *key) {
    rd.sidebar = 1;
    rd.quiet = 0;
    rd.tab = PANEL_EXTENSION;
    k_strlcpy(rd.panel, key, sizeof(rd.panel));
}

char *reader_page_text(int page) {
    KBuf b = {0};
    if (rd.doc && page >= 0 && page < rd.n) {
        PageText *t = pagetext_load(rd.doc, page, 0);
        TextPos a = {page, 0, 0}, z = {page, 1 << 30, 0};
        pagetext_copy(t, a, z, &b);
        pagetext_free(t);
    }
    return k_buf_cstr(&b);
}

void reader_theme_changed(void) {
    if (rd.doc && rd.reflow && style.sheet == SHEET_AUTO) rd.relayout_at = ui.time + 0.01;
}

/* ---- time spent ---- */

/* Frames only happen when there is something to draw, so time is measured
 * between signs of life: a long pause counts up to a limit. */
static void track_time(void) {
    static float mx, my;
    int alive = ui.mx != mx || ui.my != my || ui.nkeys || ui.pressed || ui.wheel != 0;
    mx = ui.mx;
    my = ui.my;
    if (!alive) return;
    rd.shown_at = ui.time;
    double gap = ui.time - rd.active_at;
    if (gap < 1) return;
    rd.active_at = ui.time;
    if (style.stats && GetForegroundWindow() == window_handle()) book_add_time(rd.book, K_MIN(gap, IDLE));
}

void reader_left(void) { /* another view is shown */
    rd.active_at = 0;
    remember();
}

/* ---- drawing ---- */

static void message(R r, const char *icon, const char *title, const char *detail) {
    R c = r_center(r, K_MIN(r.w - 40, 520), 190);
    ui_icon(r_top(&c, 56), icon, 40, theme.muted);
    r_top(&c, 8);
    ui_text(r_top(&c, 30), title, FONT_HEADING, theme.text, UI_CENTER);
    ui_text(r_top(&c, 26), detail, FONT_BODY, theme.muted, UI_CENTER);
}

/* No format in use reads this kind of file: one that is switched off may, and
 * otherwise the store has them. When that changes the document opens by itself. */
static void no_format(R r) {
    char ext[16], s[200];
    const Addon *off = NULL;
    path_extension(rd.path, ext, sizeof(ext));
    for (int i = 0; i < addons_count() && !off; i++) {
        const Addon *a = addons_at(i);
        for (int k = 0; a->kind == ADDON_FORMAT && !addon_enabled(a) && k < a->nextensions; k++)
            if (!k_stricmp(a->extensions[k], ext)) off = a;
    }
    message(r, ICON_WARNING, T(READER_ERROR), off ? tr_fill(s, sizeof(s), T(READER_ERROR_OFF), off->name, NULL) : T(READER_ERROR_PLUGIN));
    const char *label = off ? T(TURN_ON) : T(FORMATS);
    float w = ui_button_width(label);
    R b = r_make(r.x + (r.w - w) / 2, r.y + r.h / 2 + 45, w, 36);
    if (!ui_button(ui_id("reader.format", 0), b, label, BTN_PRIMARY, 1)) return;
    if (off) addon_enable(off->id, 1);
    else app_show_addons(ADDON_FORMAT);
}

void reader_formats_changed(void) {
    char ext[16];
    if (rd.doc || rd.status != -1 || !rd.path) return;
    path_extension(rd.path, ext, sizeof(ext));
    if (format_knows(ext)) reader_open(rd.path);
}

static void ask_password(R r) {
    R c = r_center(r, K_MIN(r.w - 40, 420), 150);
    ui_text(r_top(&c, 40), T(READER_PASSWORD), FONT_STRONG, theme.text, UI_CENTER);
    R row = r_top(&c, 40), b = r_right(&row, ui_button_width(T(OPEN)));
    r_right(&row, 8);
    u32 id = ui_id("password", 0);
    int go = ui.focus == id && ui_key(VK_RETURN, 0);
    ui_text_field(id, row, rd.password, sizeof(rd.password), T(READER_PASSWORD_HINT), NULL);
    if (ui_button(ui_id("password.ok", 0), b, T(OPEN), BTN_PRIMARY, rd.password[0] != 0)) go = 1;
    if (go && rd.password[0]) start(rd.path, 0);
}

static float widest; /* row on screen */

static void scroll_step(void) {
    if (rd.paged) {
        /* inside the row, which is taller than the view only when zoomed in */
        const Row *r = &rd.rows[reader_row_at(rd.scroll)];
        rd.target = K_CLAMP(rd.target, r->y, r->y + (double)K_MAX(r->h - rd.view.h, 0));
    } else {
        rd.target = K_CLAMP(rd.target, 0, K_MAX(rd.total - (double)rd.view.h, 0));
    }
    if (rd.scroll != rd.target) {
        rd.scroll += (rd.target - rd.scroll) * (double)(1 - expf(-ui.dt * 18));
        if (fabs(rd.scroll - rd.target) < 0.4) rd.scroll = rd.target;
        else ui.animating = 1;
    }
    widest = 0;
    for (int i = reader_row_at(rd.scroll); i <= reader_last_row(); i++) widest = K_MAX(widest, rd.rows[i].w);
    if (widest > rd.view.w) widest += 24; /* and its margins; text that fills the window has its own */
    rd.scroll_x = K_CLAMP(rd.scroll_x, 0, K_MAX(widest - rd.view.w, 0));
}

static void wheel(void) {
    static float turned;
    if (ui.wheel != 0 && ui.ctrl) {
        reader_zoom(ui.wheel > 0 ? 1.12f : 1 / 1.12f, ui.my);
    } else if (ui.wheel != 0) {
        const Row *r = &rd.rows[reader_row_at(rd.scroll)];
        double t = rd.target - (double)(ui.wheel * 120), end = r->y + (double)(r->h - rd.view.h);
        rd.goal_page = -1;
        if (!rd.paged || (t >= r->y && t <= end)) {
            rd.target = t;
        } else { /* touchpads send small fractions: a page turns once there is a whole notch */
            if ((turned > 0) != (ui.wheel > 0)) turned = 0;
            turned += ui.wheel;
            if (fabsf(turned) >= 0.99f) {
                reader_turn(turned < 0 ? 1 : -1);
                turned = 0;
            }
        }
    }
    rd.scroll_x -= ui.wheel_x * 90;
    ui.wheel = ui.wheel_x = 0;
}

/* The wheel, pressed: see ui_pan. */
static void pan(R r) {
    static float pages_due;
    float dx, dy;
    int wide = widest > rd.view.w + 1;
    for (int i = 0; i < READER_HOLES && ui.middle_pressed; i++)
        if (r_has(reader_overlay_hole(i), ui.mx, ui.my)) return;
    if (!ui_pan(ui_id("reader.pan", 0), r, wide, 1, &dx, &dy)) {
        pages_due = 0;
        return;
    }
    rd.goal_page = -1;
    rd.scroll_x += dx;
    const Row *row = &rd.rows[reader_row_at(rd.scroll)];
    double to = rd.scroll + (double)dy, end = row->y + (double)K_MAX(row->h - rd.view.h, 0);
    if (rd.paged && (to < row->y || to > end)) { /* there is no in-between: a page at a time */
        rd.scroll = rd.target = K_CLAMP(to, row->y, end);
        pages_due += dy / K_MAX(rd.view.h, 1);
        if (fabsf(pages_due) >= 1) reader_turn(pages_due > 0 ? 1 : -1), pages_due = 0;
    } else {
        rd.scroll = rd.target = to;
    }
}

/* Which page the thumb is at, beside it, while it is being moved. */
static void place_beside(R track) {
    char s[48];
    int now, total;
    reader_place(&now, &total);
    snprintf(s, sizeof(s), "%d / %d", now, total);
    float w = ui_text_width(s, FONT_STRONG) + 24;
    R b = r_make(track.x - w - 10, K_CLAMP(ui.my - 17, track.y, K_MAX(track.y + track.h - 34, track.y)), w, 34);
    ui_shadow(b, 9, 14, 0.4f);
    ui_fill(b, theme.raised, 9);
    ui_text(b, s, FONT_STRONG, theme.text, UI_CENTER);
}

static void bars(R r, R down, R across) {
    if (rd.paged) { /* a thin line of progress: there is nothing to drag */
        float part = (float)(reader_row_at(rd.scroll) + 1) / (float)rd.nrows;
        ui_fill(r_make(r.x, r.y + r.h - 3, r.w * part, 3), ui_alpha(theme.accent, 0.8f), 0);
    } else {
        float pos = (float)rd.scroll;
        u32 id = ui_id("reader.bar", 0);
        if (ui_scrollbar(id, down, &pos, r.h, (float)rd.total)) {
            rd.scroll = rd.target = (double)pos;
            rd.goal_page = -1;
            ui.animating = 1;
        }
        if (ui.active == id) place_beside(down);
    }
    if (across.w > 0) ui_scrollbar(ui_id("reader.across", 0), across, &rd.scroll_x, r.w, widest);
}

static void prefetch(int last, float scale, u32 paper) {
    for (int i = last + 1; rd.paged && i <= last + 2 && i < rd.nrows; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            const Leaf *l = &rd.leaves[k];
            const Page *p = &rd.pages[l->page];
            if (!reader_ready(l->page)) reader_prepare(l->page);
            else tiles_prefetch(rd.doc, l->page, p->w * rd.zoom, p->h * rd.zoom, scale, paper, l->y0 * rd.zoom, l->y1 * rd.zoom);
        }
    double bottom = rd.scroll + (double)rd.view.h, ahead = (double)rd.view.h * 1.5;
    for (int i = last; !rd.paged && i < rd.nrows && i <= last + 2 && rd.rows[i].y <= bottom + ahead; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            const Leaf *l = &rd.leaves[k];
            const Page *p = &rd.pages[l->page];
            float from = (float)(bottom - l->y) + l->y0 * rd.zoom, to = K_MIN(from + (float)ahead, l->y1 * rd.zoom);
            if (!reader_ready(l->page)) reader_prepare(l->page);
            else tiles_prefetch(rd.doc, l->page, p->w * rd.zoom, p->h * rd.zoom, scale, paper, K_MAX(from, l->y0 * rd.zoom), to);
        }
    int before = reader_row_at(rd.scroll) - 1;
    if (before >= 0) reader_prepare(rd.leaves[rd.rows[before].first].page);
}

static void pages(R r) {
    if (!ui.blocked && r_has(r, ui.mx, ui.my)) wheel();
    pan(r);
    scroll_step();
    ui_clip_push(r);
    Recolor recolor = style_recolor(rd.reflow);
    tiles_frame_begin(&recolor);
    float scale = rd.zoom * ui.scale;
    u32 sheet = reader_paper(), paper = rd.reflow ? sheet : 0xFFFFFFFF;
    int last = reader_last_row(), waiting = 0;
    for (int i = reader_row_at(rd.scroll); i <= last; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            const Leaf *l = &rd.leaves[k];
            R lr = reader_leaf_rect(l);
            if (!rd.reflow || rd.sheets) {
                R whole = reader_sheet_rect(l);
                ui_shadow(whole, 2, 14, 0.25f);
                ui_fill(whole, sheet, 0);
            }
            if (!reader_ready(l->page)) {
                reader_prepare(l->page);
                waiting = 1;
                if (ui.time - rd.opening_since > 0.4) {
                    float top = K_MAX(lr.y, r.y), end = K_MIN(lr.y + lr.h, r.y + r.h);
                    ui_spinner(r_make(lr.x, top, lr.w, end - top), theme.accent);
                }
                continue;
            }
            ui_clip_push(lr);
            tiles_draw(rd.doc, l->page, reader_page_rect(l), scale, paper);
            reader_layers_draw(l);
            ui_clip_pop();
        }
    if (!waiting) prefetch(last, scale, paper); /* the screen is served: get ready what comes next */
    tiles_frame_end();

    const Row *m = &rd.rows[rd.paged ? reader_row_at(rd.scroll) : reader_row_at(rd.scroll + (double)r.h * 0.4)];
    int now = rd.scroll <= 0 ? 0 : rd.leaves[m->first].page;
    static double saved;
    if (now != rd.page || fabs(saved - rd.scroll) > (double)r.h / 2) {
        int turned = now != rd.page;
        rd.page = now;
        saved = rd.scroll;
        if (turned) event(RIDA_EVENT_PAGE_CHANGED);
        remember();
    }
    if (rd.look_again && ui.time >= rd.look_again) rd.look_again = 0, reader_check_file();
    else if (rd.look_again) ui.animating = 1;
    static float zoom_told;
    float size = rd.reflow ? rd.font_scale : rd.zoom;
    if (size != zoom_told) {
        RidaEvent e;
        memset(&e, 0, sizeof(e));
        e.struct_size = sizeof(e);
        e.type = RIDA_EVENT_ZOOM_CHANGED;
        e.value = zoom_told = size;
        e.path = rd.path;
        extensions_emit(&e);
    }
    if (rd.find_open) reader_find_draw(r);
    /* the page must not take the presses meant for the scroll bars */
    static const R none = {0, 0, 0, 0};
    int tall = !rd.paged && rd.total > (double)r.h, wide = widest > r.w + 1;
    R down = tall ? r_make(r.x + r.w - 18, r.y + 4, 18, r.h - 8 - (wide ? 14 : 0)) : none;
    R across = wide ? r_make(r.x + 4, r.y + r.h - 16, r.w - 26, 14) : none;
    reader_overlay_set(3, down);
    reader_overlay_set(4, across);
    reader_mouse(r);
    reader_talk_draw();
    reader_selection_draw();
    ui_clip_pop();
    bars(r, down, across);
}

int reader_quiet(void) { return rd.doc && rd.quiet; }

static int far_from(u32 a, u32 b) {
    int d = 0;
    for (int s = 0; s < 24; s += 8) d += abs((int)(a >> s & 255) - (int)(b >> s & 255));
    return d;
}

u32 reader_ground(void) {
    u32 paper = reader_paper(), sheet, ink, link;
    if (!rd.reflow) return theme.desk;
    if (!rd.sheets) return paper;
    if (far_from(paper, theme.desk) >= 24) return theme.desk;
    style_colors(style.sheet, 1, &sheet, &ink, &link); /* black on black: the sheets would not be seen */
    return ui_mix(paper, ink, 0.13f);
}

void reader_draw(R r) {
    if (!rd.doc) {
        if (rd.opening) {
            if (ui.time - rd.opening_since > 0.25) ui_spinner(r, theme.accent);
            else ui.animating = 1;
        } else if (rd.status == RIDA_ERR_PASSWORD) {
            ask_password(r);
        } else if (rd.status == -1) {
            no_format(r);
        } else if (rd.status != RIDA_OK) {
            message(r, ICON_WARNING, T(READER_ERROR),
                    rd.status == RIDA_ERR_IO ? T(READER_ERROR_IO)
                    : rd.status == RIDA_ERR_UNSUPPORTED ? T(READER_ERROR_UNSUPPORTED) : T(READER_ERROR_FORMAT));
        } else {
            message(r, ICON_BOOK, T(READER_EMPTY), T(LIBRARY_EMPTY_HINT));
        }
        return;
    }
    if (rd.active_at == 0) rd.active_at = rd.shown_at = ui.time;
    reader_toggle_bars();
    track_time();
    float open = ui_anim(ui_id("reader.side", 0), rd.sidebar && !rd.quiet ? 1.0f : 0.0f, 20);
    if (open > 0) {
        float w = K_MIN(SIDE, ui.w * 0.45f);
        R side = r_left(&r, w * open);
        ui_clip_push(side);
        side.x -= w * (1 - open);
        side.w = w;
        reader_panel_draw(side);
        ui_clip_pop();
    }
    open = ui_anim(ui_id("reader.style", 0), rd.style_open && !rd.quiet ? 1.0f : 0.0f, 20);
    if (open > 0) {
        float w = K_MIN(SIDE + 30, ui.w * 0.5f);
        R side = r_right(&r, w * open);
        ui_clip_push(side);
        side.w = w;
        reader_style_draw(side);
        ui_clip_pop();
    }
    int resized = r.w != rd.view.w || r.h != rd.view.h;
    if (resized && rd.nrows) reader_anchor_save();
    rd.view = r;
    if (resized && rd.nrows && rd.paged) { /* rows are as tall as the view */
        reader_measure();
        reader_go_part(rd.anchor_page, rd.anchor_offset);
    }
    ui_ground(r, reader_ground());
    reader_layers_begin(r);
    if (rd.nrows) {
        reader_fit();
        reader_keys(); /* after the panels: a focused field there takes its keys first */
    }
    reader_check_layout();
    if (rd.nrows) pages(r);
    reader_toolbar_draw(r);
    reader_layers_end();
}
