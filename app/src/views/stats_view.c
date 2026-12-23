/* Reading statistics, measured on this computer and kept on it. */
#include "core/i18n.h"
#include "library/shelf.h"
#include "ui/icon.h"
#include "views/reading_style.h"
#include "views/views.h"

#include <stdio.h>
#include <stdlib.h>

#define DAYS 30
static UiScroll scroll;

static double seconds_on(int date) {
    const ReadDay *d;
    int n = books_days(&d);
    for (int i = n - 1; i >= 0 && d[i].date >= date; i--)
        if (d[i].date == date) return d[i].seconds;
    return 0;
}

/* Days in a row with some reading. Today still counts as pending. */
static int streak(void) {
    int n = 0, i = seconds_on(date_shift(0)) >= 60 ? 0 : 1;
    while (i < 5000 && seconds_on(date_shift(i)) >= 60) i++, n++;
    return n;
}

static void tile(R r, const char *icon, const char *value, const char *label) {
    ui_fill(r, theme.surface, 14);
    R in = r_inset(r, 16, 14);
    ui_icon(r_right(&in, 26), icon, 22, theme.accent);
    ui_text(r_top(&in, 32), value, FONT_TITLE, theme.text, UI_LEFT);
    ui_text(in, label, FONT_SMALL, theme.muted, UI_LEFT);
}

static float chart(R r, float y) {
    double v[DAYS], top = 600; /* ten minutes at least, or a glance would look like a feat */
    int dates[DAYS];
    char s[64], t[128];
    for (int i = 0; i < DAYS; i++) {
        dates[i] = date_shift(DAYS - 1 - i);
        v[i] = seconds_on(dates[i]);
        top = K_MAX(top, v[i]);
    }
    ui_text(r_make(r.x, y, r.w, 28), T(STATS_MONTH), FONT_HEADING, theme.text, UI_LEFT);
    y += 38;
    R box = r_make(r.x, y, r.w, 190);
    ui_fill(box, theme.surface, 14);
    R in = r_inset(box, 16, 16), foot = r_bottom(&in, 22);
    float w = in.w / DAYS;
    for (int i = 0; i < DAYS; i++) {
        R slot = r_make(in.x + (float)i * w, in.y, w, in.h);
        float h = (float)(v[i] / top) * in.h;
        int over = r_has(slot, ui.mx, ui.my);
        if (over) {
            ui.hot = ui_id("stats.day", i);
            duration_text(v[i], s, sizeof(s));
            snprintf(t, sizeof(t), "%04d-%02d-%02d   %s", dates[i] / 10000, dates[i] / 100 % 100, dates[i] % 100, s);
            ui_tooltip(r_make(slot.x, slot.y + slot.h - h - 40, slot.w, 0), t);
        }
        ui_fill(r_make(slot.x + 2, slot.y + slot.h - 3, slot.w - 4, 3), theme.active, 1.5f);
        if (h > 1) ui_fill(r_make(slot.x + 2, slot.y + slot.h - K_MAX(h, 4), slot.w - 4, K_MAX(h, 4)), over ? theme.accent_hover : theme.accent, 3);
        if (i % 5 == 4 || i == 0) {
            snprintf(s, sizeof(s), "%d", dates[i] % 100);
            ui_text(r_make(slot.x - 8, foot.y + 4, slot.w + 16, 18), s, FONT_SMALL, theme.muted, UI_CENTER);
        }
    }
    return y + 214;
}

static float most_read(R r, float y) {
    const LibItem *const *v;
    int n = K_MIN(shelf_list(SHELF_MOST_READ, SORT_TITLE, 0, "", "", &v), 8);
    if (!n) return y;
    ui_text(r_make(r.x, y, r.w, 28), T(SHELF_MOST_READ_NAME), FONT_HEADING, theme.text, UI_LEFT);
    y += 38;
    double top = v[0]->book->seconds;
    Book *open = NULL;
    for (int i = 0; i < n; i++) {
        Book *b = v[i]->book;
        char title[300], s[48];
        float h;
        R row = r_make(r.x, y, r.w, 46);
        if (ui_click(ui_id("stats.book", i), row, &h)) open = b;
        ui_fill(row, ui_alpha(theme.hover, h), 9);
        R in = r_inset(row, 10, 5);
        book_title(b, title, sizeof(title));
        duration_text(b->seconds, s, sizeof(s));
        ui_text(r_right(&in, 100), s, FONT_BODY, theme.muted, UI_RIGHT);
        ui_text(r_top(&in, 24), title, FONT_BODY, theme.text, UI_LEFT);
        ui_progress(r_make(in.x, in.y + 3, in.w - 14, 5), (float)(b->seconds / top));
        y += 50;
    }
    if (open) app_show_book(open);
    return y + 16;
}

void stats_draw(R r) {
    char s[6][48];
    u32 id = ui_id("stats.scroll", 0);
    ui_scroll_begin(id, r, &scroll);
    R in = r_make(r.x + 28, r.y, K_MIN(r.w - 64, 980), r.h);
    float y = r.y + 20 - scroll.y, start = y;
    ui_text(r_make(in.x, y, in.w, 40), T(STATISTICS), FONT_TITLE, theme.text, UI_LEFT);
    y += 44;
    y += ui_text_wrap(r_make(in.x, y, in.w, 0), style.stats ? T(STATS_HINT) : T(STATS_OFF), FONT_BODY, theme.muted, 0) + 18;

    double week = 0, total = 0;
    int year = date_shift(0) / 10000, finished = 0, this_year = 0, days = 0;
    for (int i = 0; i < 7; i++) week += seconds_on(date_shift(i));
    const ReadDay *d;
    int n = books_days(&d);
    for (int i = 0; i < n; i++) total += d[i].seconds, days += d[i].seconds >= 60;
    for (int i = 0; i < books_count(); i++) {
        u64 f = books_at(i)->finished;
        finished += f != 0;
        this_year += f && date_of(f) / 10000 == year;
    }
    duration_text(seconds_on(date_shift(0)), s[0], sizeof(s[0]));
    duration_text(week, s[1], sizeof(s[1]));
    duration_text(total, s[2], sizeof(s[2]));
    snprintf(s[3], sizeof(s[3]), "%d", streak());
    snprintf(s[4], sizeof(s[4]), "%d / %d", this_year, finished);
    duration_text(days ? total / days : 0, s[5], sizeof(s[5]));
    static const char *const icons[6] = {ICON_CLOCK, ICON_CLOCK, ICON_BOOK, ICON_FLAME, ICON_DONE, ICON_CHART};
    const char *labels[6] = {T(STATS_TODAY), T(STATS_WEEK), T(STATS_TOTAL), T(STATS_STREAK), T(STATS_FINISHED), T(STATS_AVERAGE)};
    int cols = in.w > 620 ? 3 : 2;
    float w = (in.w - (float)(cols - 1) * 12) / (float)cols;
    for (int i = 0; i < 6; i++) tile(r_make(in.x + (float)(i % cols) * (w + 12), y + (float)(i / cols) * 92, w, 80), icons[i], s[i], labels[i]);
    y += (float)(6 / cols) * 92 + 14;
    y = chart(in, y);
    y = most_read(in, y);
    ui_scroll_end(id, r, &scroll, y - start + 40);
}
