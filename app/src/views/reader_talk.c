#include "views/reader_talk.h"

#include "ai/ai.h"
#include "core/i18n.h"
#include "platform/shell.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/agent_state.h"
#include "views/beside.h"
#include "views/reader_layers.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

#define WIDTH 360.0f
#define PAD 14.0f
#define EDGE 12.0f

/* What is on the screen since the last frame, to know what the mouse is on. */
static struct { int id; R r; } badges[128];
static int nbadges;
#define FRAMED -1

static struct {
    int id;         /* the one that is open, 0 = none */
    int draft;      /* a question not sent yet, about `place` */
    Talk place;
    char text[4000];
    u32 serial;
    R at, where;    /* its mark, and the box */
    R about, page;  /* what it is about, with the mark, and the pages at that height */
    int side;       /* see beside.h */
    float view_w, zoom;
    int moved;      /* the reader has put it at px, py of the view */
    float px, py, grab_x, grab_y;
    int focus, count;
    float tail;     /* the height of what goes after the messages */
    UiScroll scroll;
    int pressed_here, hidden;
    float x, y;     /* the mouse, while hidden from the page */
} box;

/* until: it has been let go, and waits for the text of its page, which has just been opened */
static struct { int on, drag, leaf; float x0, y0, x1, y1; double until; u32 serial; } tool;
static struct { int on; RidaAnchor at; float w, h; u32 serial, no; } framed;
static struct { Highlight h; double until; u32 serial; } glow;

static void close_box(void) {
    if (box.draft) k_free(box.place.quote);
    memset(&box.place, 0, sizeof(box.place));
    box.id = box.draft = 0;
    box.text[0] = 0;
    memset(&box.where, 0, sizeof(box.where));
    box.side = -1, box.moved = 0;
    ui_focus(0);
    ui_redraw();
}

static void open_box(int id) {
    if (id == box.id) return;
    close_box();
    box.id = id;
    box.serial = rd.serial;
    box.count = 0;
    box.scroll.y = box.scroll.target = 0;
    rd.editing = -1;
    memset(&box.at, 0, sizeof(box.at));
}

int reader_talk_is_open(int id) { return id && box.id == id; }

static void open_draft(const Talk *place) {
    close_box();
    box.draft = 1;
    box.place = *place;
    box.serial = rd.serial;
    box.count = 0;
    box.focus = 1;
    rd.editing = -1;
    memset(&box.at, 0, sizeof(box.at));
}

/* ---- where they are ---- */

int reader_talk_region(Talk *t, int *page, R *q) {
    RidaPlace p;
    if (!rd.doc || !reader_anchor_find(&t->at, &p)) return 0;
    *page = p.page;
    *q = r_make(p.x, p.y, t->w * p.scale, t->h * p.scale);
    return 1;
}

int reader_region(int *page, R *q) {
    RidaPlace p;
    if (!framed.on || framed.serial != rd.serial || !rd.doc || !reader_anchor_find(&framed.at, &p)) return 0;
    *page = p.page;
    *q = r_make(p.x, p.y, framed.w * p.scale, framed.h * p.scale);
    return 1;
}

u32 reader_region_no(void) { return framed.on && framed.serial == rd.serial ? framed.no : 0; }

void reader_show_text(int page, int a, int b) {
    const PageText *t = pagetext_get(rd.doc, page);
    PageText *own = t ? NULL : pagetext_load(rd.doc, page, 0); /* it is one page */
    float y = 0;
    if (!t) t = own;
    if (t && t->n) y = t->runs[pagetext_at(t, a, 0).run].y;
    pagetext_free(own);
    reader_jump(page, y);
    reader_go_centered(page, y);
    memset(&glow, 0, sizeof(glow));
    glow.h.page_a = glow.h.page_b = page;
    glow.h.a = a, glow.h.b = b;
    glow.until = ui.time + 3.5;
    glow.serial = rd.serial;
    ui_redraw();
}

void reader_talk_go(int id) {
    Talk *t = talk_find(id);
    if (!t || !rd.doc) return;
    if (t->kind == TALK_TEXT) reader_show_text(t->page_a, t->a, t->b);
    else if (t->kind == TALK_REGION) reader_anchor_visit(rd.doc->path, &t->at);
    else reader_jump(K_CLAMP(t->page_a, 0, rd.n - 1), 0);
    if (t->n) open_box(id);
}

static void see(void *user) {
    int id = (int)(intptr_t)user;
    if (!talk_find(id)) return;
    app_go(VIEW_READER);
    reader_talk_go(id);
}

void reader_talk_came(Talk *t) {
    char s[300], n[16];
    ui_redraw();
    if (!t->n) return;
    if (GetForegroundWindow() != window_handle()) {
        FLASHWINFO f = {sizeof(f), window_handle(), FLASHW_TRAY | FLASHW_TIMERNOFG, 2, 0};
        FlashWindowEx(&f);
    }
    if (box.id == t->id && app_view() == VIEW_READER) return;
    t->unread = 1;
    talk_changed();
    snprintf(n, sizeof(n), "%d", t->page_a + 1);
    ui_toast_offer(tr_fill(s, sizeof(s), rd.reflow ? T(AI_WROTE) : T(AI_WROTE_PAGE), t->v[t->n - 1].who, n), T(AI_SEE), see, (void *)(intptr_t)t->id);
}

/* ---- asking ---- */

int reader_can_ask(void) { return ai_level() == AI_PART && rd.doc && rd.nrows; }

void reader_ask_page(void) {
    Talk t;
    if (!reader_can_ask()) return;
    memset(&t, 0, sizeof(t));
    t.page_a = t.page_b = rd.page;
    t.b = 1;
    open_draft(&t);
}

void reader_ask(void) {
    Highlight h;
    if (!reader_can_ask() || !rd.has_selection) {
        reader_region_start();
        return;
    }
    if (!reader_selection_spot(&h)) return;
    Talk t;
    memset(&t, 0, sizeof(t));
    t.kind = TALK_TEXT;
    t.page_a = h.page_a, t.a = h.a, t.page_b = h.page_b, t.b = h.b;
    t.quote = h.text;
    reader_select_none();
    open_draft(&t);
}

void reader_region_start(void) {
    if (!ai_on() || !rd.nrows) return;
    tool.on = !tool.on;
    tool.drag = 0;
    if (tool.on) reader_select_none();
}

int reader_region_on(void) { return tool.on; }

/* 0: its place cannot be told yet. */
static int framed_now(const Leaf *l) {
    float x = K_MIN(tool.x0, tool.x1), y = K_MIN(tool.y0, tool.y1), w = K_MAX(tool.x0, tool.x1) - x, h = K_MAX(tool.y0, tool.y1) - y;
    Talk t;
    int small = w * rd.zoom < 8 || h * rd.zoom < 8;
    memset(&t, 0, sizeof(t));
    if (!small && !reader_anchor_make(l->page, x, y, &t.at)) return 0;
    tool.on = tool.drag = 0;
    if (small) return 1;
    t.w = w, t.h = h;
    if (ai_level() == AI_PART) {
        t.kind = TALK_REGION;
        t.page_a = t.page_b = l->page;
        t.b = 1;
        framed.on = 0;
        open_draft(&t);
        return 1;
    }
    framed.on = 1;
    framed.at = t.at, framed.w = w, framed.h = h;
    framed.serial = rd.serial;
    framed.no++;
    ui_toast(T(AI_FRAMED));
    return 1;
}

static int region_mouse(const Leaf *l, int inside) {
    u32 id = ui_id("reader.region", 0);
    if (!ai_on() || (tool.drag && tool.serial != rd.serial)) tool.on = tool.drag = 0;
    if (tool.drag) l = &rd.leaves[K_MIN(tool.leaf, rd.nleaves - 1)];
    else if (!inside || (!tool.on && !(ui.alt && ui.pressed))) return 0;
    R p = reader_page_rect(l);
    float x = K_CLAMP((ui.mx - p.x) / rd.zoom, 0, rd.pages[l->page].w), y = K_CLAMP((ui.my - p.y) / rd.zoom, l->y0, l->y1);
    ui.cursor = UI_CURSOR_CROSS;
    if (!tool.drag) {
        if (ui.right_pressed) tool.on = 0;
        if (ui.pressed && r_has(reader_leaf_rect(l), ui.mx, ui.my)) {
            tool.drag = 1;
            tool.until = 0, tool.serial = rd.serial;
            tool.leaf = (int)(l - rd.leaves);
            tool.x0 = tool.x1 = x, tool.y0 = tool.y1 = y;
            ui.active = id;
            ui_focus(0);
            reader_select_none();
        }
        return 1;
    }
    if (!tool.until) tool.x1 = x, tool.y1 = y;
    if (ui.down && !tool.until) return 1;
    if (!tool.until) tool.until = ui.time + 10;
    if (!framed_now(l)) {
        ui.animating = 1;
        if (ui.time > tool.until) tool.on = tool.drag = 0;
    }
    return 1;
}

/* ---- on the page ---- */

int reader_talk_mouse(const Leaf *l, int inside) {
    if (region_mouse(l, inside)) return 1;
    for (int i = nbadges - 1; i >= 0 && inside && !ui.active; i--) {
        if (!r_has(badges[i].r, ui.mx, ui.my)) continue;
        ui.cursor = UI_CURSOR_HAND;
        if (badges[i].id == FRAMED) {
            ui_tooltip(badges[i].r, T(CLOSE));
            if (ui.pressed) framed.on = 0;
        } else {
            Talk *t = talk_find(badges[i].id);
            char s[240];
            if (t && t->n && box.id != t->id) {
                char *flat = markdown_flat(t->v[t->n - 1].text);
                k_strlcpy(s, flat, sizeof(s)); /* the start of it */
                k_free(flat);
                ui_tooltip(badges[i].r, s);
            }
            if (t && ui.pressed) open_box(t->id);
        }
        return 1;
    }
    return 0;
}

int reader_talk_click(TextPos p, int exact, int page, float x, float y) {
    for (int i = talk_count() - 1; i >= 0; i--) {
        Talk *t = talk_at(i);
        int at, on = 0;
        R q;
        if (t->kind == TALK_TEXT) on = exact && t->page_a <= p.page && t->page_b >= p.page && reader_spot_has(&t->spot, p);
        else if (t->kind == TALK_REGION) on = reader_talk_region(t, &at, &q) && at == page && r_has(q, x, y);
        if (!on) continue;
        open_box(t->id);
        return 1;
    }
    return 0;
}

static const Leaf *leaf_with(int page, float y) {
    for (int r = reader_row_at(rd.scroll), end = reader_last_row(); r <= end; r++)
        for (int k = rd.rows[r].first; k < rd.rows[r].first + rd.rows[r].n; k++)
            if (rd.leaves[k].page == page && y >= rd.leaves[k].y0 && y <= rd.leaves[k].y1) return &rd.leaves[k];
    return NULL;
}

static int on_screen(int a, int b) {
    for (int r = reader_row_at(rd.scroll), end = reader_last_row(); r <= end; r++)
        for (int k = rd.rows[r].first; k < rd.rows[r].first + rd.rows[r].n; k++)
            if (rd.leaves[k].page >= a && rd.leaves[k].page <= b) return 1;
    return 0;
}

static int region_draw(int page, R q, u32 color, R *last) {
    int any = 0;
    for (int r = reader_row_at(rd.scroll), end = reader_last_row(); r <= end; r++)
        for (int k = rd.rows[r].first; k < rd.rows[r].first + rd.rows[r].n; k++) {
            const Leaf *l = &rd.leaves[k];
            if (l->page != page || q.y > l->y1 || q.y + q.h < l->y0) continue;
            R p = reader_page_rect(l), s = r_make(p.x + q.x * rd.zoom, p.y + q.y * rd.zoom, q.w * rd.zoom, q.h * rd.zoom);
            ui_clip_push(reader_leaf_rect(l));
            ui_fill(s, color, 5);
            ui_clip_pop();
            *last = s;
            any = 1;
        }
    return any;
}

static void badge(int id, R r, u32 color, const char *icon, int fresh) {
    for (int i = 0; i < nbadges; i++)
        if (badges[i].r.x < r.x + r.w && r.x < badges[i].r.x + badges[i].r.w && badges[i].r.y < r.y + r.h && r.y < badges[i].r.y + badges[i].r.h) r.x += r.w + 3, i = -1;
    if (nbadges == K_COUNT(badges) || !ui_visible(r)) return;
    float h = ui_anim(ui_id("talk.badge", id), r_has(r, ui.mx, ui.my) ? 1.0f : 0.0f, 22), s = r.w + 3 * h;
    R b = r_center(r, s, s);
    ui_shadow(b, s / 2, 8, 0.3f);
    ui_fill(b, color, s / 2);
    if (icon) ui_icon(b, icon, 14, 0xFFFFFFFF);
    else agent_dots(b, 3.4f, 0xFFFFFFFF);
    if (fresh) ui_fill(r_make(b.x + b.w - 8, b.y - 1, 9, 9), theme.accent, 4.5f);
    badges[nbadges].id = id;
    badges[nbadges++].r = r;
}

/* From side to side, the pages that are at the height of r. Where the text flows,
 * a page has no paper of its own: its margins are as free as the rest. */
static R pages_at(R r) {
    R all = r;
    for (int i = reader_row_at(rd.scroll), end = reader_last_row(); i <= end; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            R l = reader_leaf_rect(&rd.leaves[k]);
            if (l.y >= r.y + r.h || r.y >= l.y + l.h) continue;
            const PageText *t = rd.reflow ? pagetext_get(rd.doc, rd.leaves[k].page) : NULL;
            if (!t || !t->n) all = r_union(all, l);
            else for (int j = 0; j < t->n; j++) all = r_union(all, r_make(l.x + t->runs[j].x * rd.zoom, r.y, t->runs[j].w * rd.zoom, r.h));
        }
    return all;
}

static void draw_one(Talk *t, int current) {
    u32 color = talk_colors[t->color];
    R last = {0, 0, 0, 0}, all = last, q;
    int page, some = 0;
    if (t->kind == TALK_TEXT) {
        t->spot.page_a = t->page_a, t->spot.a = t->a, t->spot.page_b = t->page_b, t->spot.b = t->b, t->spot.text = t->quote;
        if (!on_screen(t->page_a, t->page_b)) return;
        some = reader_spot_draw(&t->spot, ui_alpha(color, current ? 0.5f : 0.3f), &last, &all);
        if (t->spot.a != t->a || t->spot.b != t->b) t->a = t->spot.a, t->b = t->spot.b, talk_changed(); /* the text had moved */
        last = r_make(last.x + last.w + 4, last.y + (last.h - 22) / 2, 22, 22);
    } else if (t->kind == TALK_REGION) {
        if (!reader_talk_region(t, &page, &q)) return;
        some = region_draw(page, q, ui_alpha(color, current ? 0.3f : 0.18f), &last);
        all = last;
        last = r_make(last.x + last.w - 12, last.y - 10, 22, 22);
    } else {
        const Leaf *l = leaf_with(t->page_a, 0);
        if (l) some = 1, last = reader_leaf_rect(l), last = r_make(K_MIN(last.x + last.w, rd.view.x + rd.view.w - 20) - 36, last.y + 12, 22, 22);
    }
    if (!some) return;
    if (current) box.at = last, box.about = all.w > 0 ? r_union(all, last) : last, box.page = pages_at(box.about);
    if (t->n) badge(t->id, last, color, agent_thinks(t) && !current ? NULL : ICON_TALK, t->unread); /* open, the box has the dots */
}

void reader_talk_draw(void) {
    R last, q;
    int page;
    nbadges = 0;
    box.at.w = 0; /* until its mark is seen to be on the screen */
    for (int i = 0; i < talk_count(); i++) draw_one(talk_at(i), talk_at(i)->id == box.id);
    if (box.draft) draw_one(&box.place, 1);
    if (reader_region(&page, &q) && region_draw(page, q, ui_alpha(theme.accent, 0.22f), &last))
        badge(FRAMED, r_make(last.x + last.w - 12, last.y - 10, 22, 22), theme.accent, ICON_CLOSE, 0);
    if (tool.drag && tool.leaf < rd.nleaves) {
        R p = reader_page_rect(&rd.leaves[tool.leaf]);
        float x = K_MIN(tool.x0, tool.x1), y = K_MIN(tool.y0, tool.y1), w = K_MAX(tool.x0, tool.x1) - x, h = K_MAX(tool.y0, tool.y1) - y;
        ui_fill(r_make(p.x + x * rd.zoom, p.y + y * rd.zoom, w * rd.zoom, h * rd.zoom), ui_alpha(theme.accent, 0.25f), 5);
    }
    if (glow.until > ui.time && glow.serial == rd.serial) {
        reader_spot_draw(&glow.h, ui_alpha(theme.accent, 0.5f * (float)K_MIN(glow.until - ui.time, 1)), &last, NULL);
        ui.animating = 1;
    }
}

/* ---- the box ---- */

static void say(Talk *t, const char *text) {
    if (!text[strspn(text, " \r\n\t")]) return;
    if (box.draft) {
        t = talk_new(&box.place, NULL);
        k_free(box.place.quote);
        memset(&box.place, 0, sizeof(box.place));
        box.draft = 0;
        box.id = t->id;
    }
    talk_say(t, NULL, text, NULL);
    box.text[0] = 0;
    box.focus = 1;
}

/* What can be said with a click: the answers that the agent offers or, at the
 * start, the usual questions. */
static int choices(const Talk *t, char v[4][140]) {
    int n = 0;
    if (!t->n) {
        const char *usual[4] = {T(AI_EXPLAIN), T(AI_SUMMARIZE), T(AI_TRANSLATE), T(AI_EXAMPLE)};
        for (; n < 4 && !*box.text; n++) k_strlcpy(v[n], usual[n], 140);
        return n;
    }
    const TalkMessage *m = &t->v[t->n - 1];
    for (const char *p = m->who ? m->options : NULL; p && *p && n < 4;) {
        const char *e = strchr(p, '|');
        size_t k = e ? (size_t)(e - p) : strlen(p);
        memcpy(v[n], p, K_MIN(k, (size_t)139));
        v[n++][K_MIN(k, (size_t)139)] = 0;
        p = e ? e + 1 : NULL;
    }
    return n;
}

/* One after another, and below when there is no room. Returns the height. */
static float chips(R r, char v[4][140], int n, int draw, int *chosen) {
    float x = 0, y = 0;
    for (int i = 0; i < n; i++) {
        float w = K_MIN(ui_text_width(v[i], FONT_SMALL) + 22, r.w), h = 0;
        if (x > 0 && x + w > r.w) x = 0, y += 34;
        if (draw) {
            R c = r_make(r.x + x, r.y + y, w, 28);
            if (ui_click(ui_id("talk.chip", i), c, &h)) *chosen = i;
            ui_fill(c, ui_mix(theme.accent_soft, theme.accent, 0.25f * h), 14);
            ui_text(r_inset(c, 10, 0), v[i], FONT_SMALL, theme.text, UI_CENTER);
        }
        x += w + 6;
    }
    return n ? y + 28 + 10 : 0;
}

/* An agent writes in Markdown; the reader, as they please, but formulas are for both. */
static int manner(const TalkMessage *m) { return m->who ? MD_CHAT : MD_PLAIN; }
static float message_height(const TalkMessage *m, float w) { return 20 + markdown_measure(w - 20, m->text, manner(m)) + 18 + (m->source ? 34 : 0); }

/* The passage that a message leads to. */
static void source(const TalkMessage *m, R b) {
    char s[200], name[60], n[16];
    float over;
    size_t k = 0;
    if (!rd.reflow) {
        snprintf(n, sizeof(n), "%d", m->page + 1);
        k = (size_t)snprintf(s, sizeof(s), "%s: ", tr_fill(name, sizeof(name), T(PAGE_N), n, NULL));
    }
    reader_talk_flat(m->source, s + k, sizeof(s) - k);
    if (ui_click(ui_id("talk.source", m->id), b, &over)) reader_show_text(K_CLAMP(m->page, 0, rd.n - 1), m->a, m->b);
    ui_fill(b, ui_mix(theme.accent_soft, theme.accent, 0.25f * over), 8);
    R in = r_inset(b, 8, 0);
    ui_icon(r_left(&in, 18), ICON_BOOK, 14, theme.accent);
    r_left(&in, 4);
    ui_text(in, s, FONT_SMALL, theme.text, UI_LEFT);
}

static void messages(const Talk *t, const char *who, R r, float y) {
    for (int i = 0; i < t->n; i++) {
        const TalkMessage *m = &t->v[i];
        R b = r_make(r.x, y, r.w, message_height(m, r.w) - 4);
        y += b.h + 4;
        if (!ui_visible(b)) continue;
        if (!m->who) ui_fill(b, theme.accent_soft, 9);
        ui_text(r_make(b.x + 10, b.y + 5, b.w - 20, 18), m->who ? m->who : T(AI_YOU), FONT_SMALL, m->who ? theme.accent : theme.muted, UI_LEFT);
        markdown_say(r_make(b.x + 10, b.y + 24, b.w - 20, 0), m->text, manner(m), (u32)m->id);
        if (m->source) source(m, r_make(b.x + 8, b.y + b.h - 36, b.w - 16, 28));
    }
    agent_tail(t, who, r_make(r.x, y, r.w, 0), 1);
}

static void undo_removal(void *none) {
    (void)none;
    int id = talk_bring_back();
    if (id) open_box(id);
}

static void keep(const Talk *t) {
    Highlight h;
    memset(&h, 0, sizeof(h));
    h.page_a = t->page_a, h.a = t->a, h.page_b = t->page_b, h.b = t->b;
    h.color = K_MAX(t->color - 1, 0);
    h.text = k_strdup(t->quote ? t->quote : "");
    for (int i = 0; i < t->n && !h.note; i++)
        if (t->v[i].who) h.note = markdown_flat(t->v[i].text);
    reader_highlight_keep(&h);
    ui_toast(T(AI_KEPT));
}

static void content(Talk *t, R p, float middle, float quote, float field, float content_h) {
    char v[4][140];
    int n = choices(t, v), chosen = -1, send = 0;
    u32 area = ui_id("talk.text", 0), scroll = ui_id("talk.scroll", 0);
    const char *who = t->n && t->v[t->n - 1].who ? t->v[t->n - 1].who : t->who;
    int busy;
    if (!who) who = ai_guest(&busy);
    R in = r_inset(p, PAD, 10), top = r_top(&in, 38);
    int close = ui_icon_button(ui_id("talk.close", 0), r_right(&top, 32), ICON_CLOSE, T(CLOSE), 0), gone = 0;
    if (!box.draft) {
        gone = ui_icon_button(ui_id("talk.remove", 0), r_right(&top, 32), ICON_TRASH, T(REMOVE), 0);
        if (t->n && ui_icon_button(ui_id("talk.copy", 0), r_right(&top, 32), ICON_COPY, T(COPY), 0)) reader_talk_copy(t);
        if (t->kind == TALK_TEXT && ui_icon_button(ui_id("talk.keep", 0), r_right(&top, 32), ICON_HIGHLIGHT, T(AI_KEEP), 0)) keep(t);
    }
    ui_text(r_top(&top, 20), who ? who : T(AI_AGENT), FONT_STRONG, theme.text, UI_LEFT);
    agent_presence(top);
    r_top(&in, 6);
    if (quote > 0) {
        R q = r_top(&in, quote);
        ui_fill(r_make(q.x, q.y + 2, 3, q.h - 10), talk_colors[t->color], 1.5f);
        char s[400];
        ui_text_wrap(r_make(q.x + 12, q.y, q.w - 12, 0), reader_talk_flat(t->quote, s, sizeof(s)), FONT_SMALL, theme.muted, 2);
    }
    if (t->n) {
        R m = r_top(&in, middle);
        float mw = m.w - (content_h > m.h + 1 ? 12 : 0), tail = agent_tail(t, who, r_make(0, 0, mw, 0), 0);
        if (box.count != t->n || box.tail != tail) { /* the last one, from its start */
            float last = message_height(&t->v[t->n - 1], mw) + tail;
            box.scroll.content = content_h; /* already: the target is kept inside it */
            box.scroll.target = K_MAX(content_h - K_MAX(m.h, last), 0);
            box.count = t->n;
            box.tail = tail;
        }
        ui_scroll_begin(scroll, m, &box.scroll);
        messages(t, who, r_make(m.x, m.y, mw, m.h), m.y - box.scroll.y);
        ui_scroll_end(scroll, m, &box.scroll, content_h);
        r_top(&in, 8);
    }
    float c = chips(in, v, n, 1, &chosen);
    r_top(&in, c);
    R row = r_top(&in, field), go = r_right(&row, 40);
    if (box.focus) ui_focus(area), box.focus = 0;
    if (ui.focus == area && !ui.blocked && !ui.shift) { /* with Shift, another line. The key may have come a frame before */
        int k = 0;
        for (int i = 0; i < ui.nchars; i++)
            if (ui.chars[i] == '\r') send = 1;
            else ui.chars[k++] = ui.chars[i];
        ui.nchars = k;
    }
    ui_text_area(area, row, box.text, sizeof(box.text), t->n ? T(AI_ANSWER_HINT) : T(AI_ASK_HINT));
    if (ui_icon_button(ui_id("talk.send", 0), r_make(go.x + 6, go.y + go.h - 36, 34, 34), ICON_SEND, T(AI_SEND), *box.text != 0)) send = 1;
    if (chosen >= 0) say(t, v[chosen]);
    else if (send) say(t, box.text);
    if (gone) {
        talk_remove(t->id);
        close_box();
        ui_toast_offer(T(AI_REMOVED), T(UNDO), undo_removal, NULL);
    } else if (close) {
        close_box();
    }
}

/* By its head, wherever the reader wants it; a double click puts it back. */
static void drag_box(R r, R *p) {
    if (ui.active == ui_id("talk.drag", 0) && ui.down) {
        float x = ui.mx - box.grab_x, y = ui.my - box.grab_y;
        if (fabsf(x - p->x) > 3 || fabsf(y - p->y) > 3) box.moved = 1;
        if (box.moved) box.px = x - r.x, box.py = y - r.y;
    }
    if (box.moved) p->x = r.x + box.px, p->y = r.y + box.py;
}

static void grab_box(R p, int mine) {
    u32 id = ui_id("talk.drag", 0);
    int on = mine && ui.hot == ui_id("talk.box", 0) && r_has(r_make(p.x, p.y, p.w, 48), ui.mx, ui.my); /* not on a button */
    if (on && ui.pressed && !ui.active) {
        ui.active = id;
        box.grab_x = ui.mx - p.x, box.grab_y = ui.my - p.y;
        if (ui.clicks == 2) box.moved = 0, box.side = -1, ui.active = 0, ui_redraw();
    }
    if (ui.active == id || (on && !ui.active)) ui.cursor = UI_CURSOR_MOVE;
}

void reader_talk_begin(R r) {
    box.hidden = 0;
    if ((box.id || box.draft) && (box.serial != rd.serial || !rd.doc)) close_box();
    Talk *t = box.draft ? &box.place : box.id ? talk_find(box.id) : NULL;
    if (box.id && !t) close_box();
    if (!ui.blocked) {
        if (tool.on && ui_key(VK_ESCAPE, 0)) tool.on = tool.drag = 0;
        else if (t && ui_key(VK_ESCAPE, 0)) close_box(), t = NULL;
        else if (reader_region_no() && !rd.has_selection && !ui_typing() && !rd.find_open && ui_key(VK_ESCAPE, 0)) framed.on = 0;
    }
    if (!t || !rd.nrows) {
        reader_overlay_set(5, r_make(0, 0, 0, 0));
        return;
    }
    if (t->unread && ui.blocked == 0) t->unread = 0, talk_changed();
    float w = K_MIN(WIDTH, r.w - 2 * EDGE), in = w - 2 * PAD, content_h = 0;
    char v[4][140], flat[400];
    for (int i = 0; i < t->n; i++) content_h += message_height(&t->v[i], in);
    content_h += agent_tail(t, NULL, r_make(0, 0, in, 0), 0);
    if (content_h > r.h * 0.42f) { /* there will be a scroll bar */
        content_h = 0;
        for (int i = 0; i < t->n; i++) content_h += message_height(&t->v[i], in - 12);
        content_h += agent_tail(t, NULL, r_make(0, 0, in - 12, 0), 0);
    }
    float middle = K_MIN(content_h, r.h * 0.42f), quote = t->quote && !t->n ? ui_text_measure(in - 12, reader_talk_flat(t->quote, flat, sizeof(flat)), FONT_SMALL, 2) + 12 : 0;
    float field = K_CLAMP(ui_text_area_height(in - 40, box.text), 40, 120);
    float h = 20 + 38 + 6 + quote + (t->n ? middle + 8 : 0) + chips(r_make(0, 0, in, 0), v, choices(t, v), 0, NULL) + field;
    R p = r_make(r.x + r.w - w - EDGE - 12, r.y + r.h - h - 80, w, h); /* its place is not on the screen */
    if (box.view_w != r.w || box.zoom != rd.zoom) box.side = -1, box.view_w = r.w, box.zoom = rd.zoom;
    if (box.at.w > 0) p = beside(r_make(r.x + EDGE, r.y + EDGE, r.w - 2 * EDGE - 12, r.h - 2 * EDGE), box.page, box.about, w, h, &box.side);
    drag_box(r, &p);
    p.x = K_CLAMP(p.x, r.x + EDGE, K_MAX(r.x + r.w - w - EDGE - 12, r.x + EDGE));
    p.y = K_CLAMP(p.y, r.y + EDGE, K_MAX(r.y + r.h - h - EDGE, r.y + EDGE));
    int over = !ui.blocked && r_has(p, ui.mx, ui.my), going_on = ui.down || ui.released;
    if (ui.pressed) {
        box.pressed_here = over;
        if (!over && r_has(r, ui.mx, ui.my) && !box.text[strspn(box.text, " \r\n\t")]) { /* pressing elsewhere closes it, unless something was being written */
            close_box();
            reader_overlay_set(5, r_make(0, 0, 0, 0));
            return;
        }
    }
    int mine = going_on ? box.pressed_here : over;
    float mx = ui.mx, my = ui.my;
    if (!mine) ui.mx = ui.my = -1;
    ui_lift_begin();
    ui_shadow(p, 13, 22, 0.45f);
    ui_fill(p, theme.raised, 13);
    if (mine) ui.hot = ui_id("talk.box", 0), ui.cursor = UI_CURSOR_ARROW;
    content(t, p, middle, quote, field, content_h);
    grab_box(p, mine);
    ui_lift_end(1);
    ui.mx = mx, ui.my = my;
    box.where = p;
    reader_overlay_set(5, box.id || box.draft ? p : r_make(0, 0, 0, 0));
    if (mine) {
        box.hidden = 1;
        box.x = mx, box.y = my;
        ui.mx = ui.my = -1;
        ui.pressed = ui.right_pressed = 0;
        ui.wheel = ui.wheel_x = 0;
    }
    if (!going_on) box.pressed_here = 0;
}

void reader_talk_end(void) {
    static struct { double scroll; float x, zoom; R at, about; } was;
    if (box.hidden) ui.mx = box.x, ui.my = box.y;
    box.hidden = 0;
    if (!box.id && !box.draft) return;
    if (was.scroll != rd.scroll || was.x != rd.scroll_x || was.zoom != rd.zoom || memcmp(&was.at, &box.at, sizeof(R)) || memcmp(&was.about, &box.about, sizeof(R))) ui.animating = 1; /* the box goes after its mark */
    was.scroll = rd.scroll, was.x = rd.scroll_x, was.zoom = rd.zoom, was.at = box.at, was.about = box.about;
}
