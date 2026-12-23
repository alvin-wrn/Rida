/* Floating bars of the reader: page and zoom below, search above. */
#include "addons/extensions.h"
#include "ai/ai.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "platform/speech.h"
#include "platform/window.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"

#include <stdio.h>
#include <stdlib.h>

static R bars[READER_HOLES]; /* below, search, name, the two scroll bars, and a conversation */

void reader_overlay_set(int i, R r) { bars[i] = r; }

R reader_overlay_hole(int i) {
    static const R none = {0, 0, 0, 0};
    return i < K_COUNT(bars) ? bars[i] : none;
}

/* ---- reading aloud: page after page ---- */

static int reading = -1; /* page being read aloud */
static u32 reading_serial;

typedef struct Say { Document *d; int page; u32 serial; char *text; } Say;

static void say_work(void *arg) {
    Say *s = arg;
    PageText *t = pagetext_load(s->d, s->page, 0);
    TextPos a = {s->page, 0, 0}, z = {s->page, 1 << 30, 0};
    KBuf b = {0};
    pagetext_copy(t, a, z, &b);
    s->text = k_buf_cstr(&b);
    /* a line break is not a pause; a word cut by a hyphen is one word */
    char *o = s->text;
    for (const char *p = s->text; *p; p++) {
        if (*p == '-' && (p[1] == '\n' || p[1] == '\r')) p += p[1] == '\r' && p[2] == '\n' ? 2 : 1;
        else *o++ = *p == '\n' || *p == '\r' ? ' ' : *p;
    }
    *o = 0;
    pagetext_free(t);
}

static void say_done(void *arg) {
    Say *s = arg;
    if (s->serial == reading_serial && reading == s->page) {
        const char *p = s->text;
        while (*p == ' ') p++;
        /* a page without text (a picture, a scan) must not end the reading in
         * silence: say nothing and let the next one follow */
        speech_say(*p ? p : " ");
    }
    k_free(s->text);
    document_unref(s->d);
    k_free(s);
    ui_redraw();
}

static double said_at;

static void say_page(int page) {
    Say *s = k_alloc(sizeof(*s));
    document_ref(rd.doc);
    s->d = rd.doc;
    s->page = reading = page;
    s->serial = ++reading_serial;
    said_at = ui.time;
    job_run(JOB_NOW, say_work, say_done, s);
}

void reader_read_aloud(int on) {
    speech_stop();
    speech_language(NULL, NULL, 0);
    if (on && rd.nrows && speech_available()) {
        say_page(rd.page);
    } else {
        reading = -1;
        reading_serial++;
    }
}

static void quiet(void *none) { (void)none, reader_read_aloud(0); }

void reader_say(const char *text, const char *language, char *got, size_t size) {
    reader_read_aloud(0);
    speech_language(language, got, size);
    speech_say(text);
    ui_toast_offer(T(AI_SPEAKING), T(STOP_READING), quiet, NULL);
}

static void read_on(void) {
    static double checked;
    if (reading < 0) return;
    if (!rd.doc || !rd.nrows) {
        reader_read_aloud(0);
        return;
    }
    if (ui.time - checked > 0.5) {
        checked = ui.time;
        if (ui.time - said_at > 1.5 && !speech_talking()) {
            if (reading + 1 < rd.n) {
                int next = reading + 1;
                reader_go(next, 0);
                say_page(next);
            } else {
                reader_read_aloud(0);
            }
        }
    }
    ui.animating = 1;
}

/* ---- lower bar ---- */

void reader_toolbar_draw(R r) {
    char s[64];
    static char typed[16];
    u32 field = ui_id("bar.page", 0);
    int now, total, back = reader_can_return(), voice = speech_available(), run = -1, ai = ai_on();
    ExtCommand ext[8];
    int next = extension_commands(RIDA_PLACE_READER, ext, 8);
    read_on();
    memset(&bars[0], 0, sizeof(R));
    if (!rd.nrows) return;
    reader_place(&now, &total);
    float w = 10 + 36 * 7 + 8 + 58 + 62 + 8 + (float)(back + voice + ai) * 36;
    while (next > 0 && w + (float)next * 36 + 8 > r.w) next--;
    if (next) w += (float)next * 36 + 8;
    int zoom = r.w >= w + 36 * 2 + 46 + 8 + (rd.reflow ? 0 : 36) + 20; /* the first to go when there is no room */
    if (zoom) w += 36 * 2 + 46 + 8 + (rd.reflow ? 0 : 36);
    R b = r_make(r.x + (r.w - w) / 2, r.y + r.h - 62, w, 46);
    if (b.x < r.x + 4) b.x = r.x + 4;
    /* it goes away while reading, and comes back when the pointer goes there */
    int close_by = ui.my > r.y + r.h - 110 && r_has(r, ui.mx, ui.my), idle = ui.time - rd.shown_at > 2.5;
    int hide = !close_by && ui.focus != field && !rd.style_open && (rd.quiet || (idle && rd.scroll > 0));
    if (!hide && !close_by && !idle) ui.animating = 1; /* so that it can leave by itself */
    float show = rd.bars = ui_anim(ui_id("bar.show", 0), hide ? 0.0f : 1.0f, 14);
    /* the name of the file is only wanted for a moment, and never while typing over it */
    int name = !rd.quiet && (!idle || r_has(bars[2], ui.mx, ui.my));
    reader_chip_draw(r, ui_anim(ui_id("chip.show", 0), name ? 1.0f : 0.0f, 14));
    b.y += (1 - show) * 80;
    bars[0] = b;
    if (show <= 0.01f) return;
    ui_shadow(b, 13, 20, 0.4f);
    ui_fill(b, theme.raised, 13);
    R in = r_inset(b, 5, 5);
#define ITEM(name, icon, tip, sel) ui_icon_button(ui_id(name, 0), r_left(&in, 36), icon, tip, sel)
    if (ITEM("bar.contents", ICON_CONTENTS, T(SIDE_PANEL), rd.sidebar)) rd.sidebar = !rd.sidebar;
    if (back && ITEM("bar.back", ICON_RETURN, T(GO_BACK), 0)) reader_return();
    r_left(&in, 8);
    if (ITEM("bar.prev", rd.paged ? ICON_BACK : ICON_UP, T(PREVIOUS), 0)) rd.paged ? reader_turn(-1) : reader_go_place(now - 1);
    int editing = ui.focus == field;
    if (!editing) snprintf(typed, sizeof(typed), "%d", now);
    if (editing && ui_key(VK_RETURN, 0)) {
        reader_go_place(K_CLAMP(atoi(typed), 1, total));
        ui_focus(0);
    }
    ui_text_field(field, r_left(&in, 58), typed, sizeof(typed), "", NULL);
    R of = r_left(&in, 62);
    of.x += 8;
    snprintf(s, sizeof(s), "/ %d", total);
    ui_text(of, s, FONT_BODY, theme.muted, UI_LEFT);
    if (ITEM("bar.next", rd.paged ? ICON_FORWARD : ICON_DOWN, T(NEXT), 0)) rd.paged ? reader_turn(1) : reader_go_place(now + 1);
    r_left(&in, 8);
    if (zoom) {
        float mid = rd.view.y + rd.view.h / 2;
        if (ITEM("bar.out", ICON_MINUS, T(ZOOM_OUT), 0)) reader_zoom(1 / 1.15f, mid);
        snprintf(s, sizeof(s), "%d%%", (int)((rd.reflow ? rd.font_scale : rd.zoom) * 100 + 0.5f));
        ui_text(r_left(&in, 46), s, FONT_SMALL, theme.text, UI_CENTER);
        if (ITEM("bar.in", ICON_PLUS, T(ZOOM_IN), 0)) reader_zoom(1.15f, mid);
        int page = rd.fit == FIT_PAGE;
        if (!rd.reflow && ITEM("bar.fit", page ? ICON_FIT_WIDTH : ICON_FIT_PAGE, page ? T(FIT_WIDTH) : T(FIT_PAGE), 0)) {
            rd.fit = page ? FIT_WIDTH : FIT_PAGE;
            reader_fit();
        }
        r_left(&in, 8);
    }
    int marked = reader_bookmark_here() >= 0;
    if (ITEM("bar.mark", ICON_BOOKMARK, marked ? T(BOOKMARK_REMOVE) : T(BOOKMARK_ADD), marked)) reader_bookmark_toggle();
    if (voice && ITEM("bar.speak", reading >= 0 ? ICON_STOP : ICON_SPEAK, reading >= 0 ? T(STOP_READING) : T(READ_ALOUD), reading >= 0))
        reader_read_aloud(reading < 0);
    if (ai && ITEM("bar.region", ICON_REGION, ai_level() == AI_PART ? T(AI_ASK_REGION) : T(AI_SHOW_REGION), reader_region_on())) reader_region_start();
    if (ITEM("bar.find", ICON_SEARCH, T(FIND), rd.find_open)) {
        if (rd.find_open) rd.find_open = 0, search_stop();
        else reader_find_open();
    }
    for (int i = 0; i < next; i++) {
        if (!i) r_left(&in, 8);
        if (ui_icon_button(ui_id("bar.ext", i), r_left(&in, 36), ext[i].icon ? ext[i].icon : ICON_EXTENSION, ext[i].title, ext[i].selected)) run = i;
    }
    if (ITEM("bar.style", ICON_TEXT, T(READING_STYLE), rd.style_open)) rd.style_open = !rd.style_open;
    if (ITEM("bar.full", ICON_FULLSCREEN, T(FULLSCREEN), 0)) reader_full_screen();
    if (run >= 0) extension_run(ext[run]);
}

/* ---- search ---- */

void reader_find_show(int hit) {
    const Match *m;
    int n = search_matches(&m), hits = search_hits();
    if (!hits) return;
    hit = hit < 1 ? hits : hit > hits ? 1 : hit;
    for (int i = 0; i < n; i++)
        if (m[i].group == hit) {
            rd.find_hit = hit;
            reader_go_centered(m[i].page, m[i].r.y);
            return;
        }
}

static void found_draw(void) {
    const Match *m;
    int n = search_matches(&m);
    for (int i = reader_row_at(rd.scroll), end = reader_last_row(); i <= end && n; i++)
        for (int k = rd.rows[i].first; k < rd.rows[i].first + rd.rows[i].n; k++) {
            const Leaf *l = &rd.leaves[k];
            if (!reader_ready(l->page)) continue;
            R p = reader_page_rect(l);
            int lo = 0, hi = n; /* sorted by page */
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                if (m[mid].page < l->page) lo = mid + 1;
                else hi = mid;
            }
            ui_clip_push(reader_leaf_rect(l));
            for (; lo < n && m[lo].page == l->page; lo++) {
                R q = r_make(p.x + m[lo].r.x * rd.zoom, p.y + m[lo].r.y * rd.zoom, m[lo].r.w * rd.zoom, m[lo].r.h * rd.zoom);
                if (ui_visible(q)) ui_fill(q, m[lo].group == rd.find_hit ? ui_alpha(theme.accent, 0.5f) : theme.found, 2);
            }
            ui_clip_pop();
        }
}

void reader_find_draw(R r) {
    const Match *m;
    memset(&bars[1], 0, sizeof(R));
    if (!rd.find_open) return;
    found_draw();
    int n = search_matches(&m), hits = search_hits();
    float w = K_MIN(450, r.w - 40);
    R b = r_make(r.x + r.w - w - 20, r.y + 12, w, 46);
    bars[1] = b;
    ui_shadow(b, 13, 20, 0.4f);
    ui_fill(b, theme.raised, 13);
    R in = r_inset(b, 5, 5);
    int go = 0, typing = ui.focus == ui_id("find.text", 0);
    if (ui_icon_button(ui_id("find.close", 0), r_right(&in, 36), ICON_CLOSE, T(CLOSE), 0)) {
        rd.find_open = 0;
        search_stop();
    }
    if (ui_icon_button(ui_id("find.next", 0), r_right(&in, 36), ICON_DOWN, T(NEXT), 0) || (typing && ui_key(VK_RETURN, 0))) go = 1;
    if (ui_icon_button(ui_id("find.prev", 0), r_right(&in, 36), ICON_UP, T(PREVIOUS), 0) || (typing && ui_key(VK_RETURN, 2))) go = -1;
    R c = r_right(&in, 112);
    char a[16], z[16], s[64] = "";
    snprintf(a, sizeof(a), "%d", rd.find_hit);
    snprintf(z, sizeof(z), search_full() ? "%d+" : "%d", hits);
    if (search_running() && !hits) ui_spinner(c, theme.accent);
    else if (hits) tr_fill(s, sizeof(s), T(FIND_COUNT), a, z);
    else if (rd.find[0] && !rd.find_at) k_strlcpy(s, search_no_text() ? T(FIND_NO_TEXT) : T(FIND_NONE), sizeof(s));
    ui_text(c, s, FONT_SMALL, theme.muted, UI_CENTER);
    if (search_no_text() && r_has(c, ui.mx, ui.my)) {
        ui.hot = ui_id("find.why", 0);
        ui_tooltip(c, T(FIND_NO_TEXT_HINT));
    }
    if (ui_text_field(ui_id("find.text", 0), in, rd.find, sizeof(rd.find), T(FIND), ICON_SEARCH)) {
        rd.find_at = ui.time + 0.25;
        rd.find_hit = 0;
    }
    if (rd.find_at && ui.time >= rd.find_at) {
        rd.find_at = 0;
        rd.find_hit = 0;
        search_start(rd.doc, rd.find, rd.page);
    }
    if (rd.find_at) ui.animating = 1;
    if (go && hits) {
        reader_find_show(rd.find_hit + go);
    } else if (!rd.find_hit && hits) { /* first result: the next one from here */
        int k = 0;
        while (k < n && m[k].page < rd.page) k++;
        if (k < n) reader_find_show(m[k].group);
        else if (!search_running()) reader_find_show(1);
    }
}
