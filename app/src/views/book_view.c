/* Everything about one document: its details, its numbers and its file. */
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/paths.h"
#include "library/bin.h"
#include "library/covers.h"
#include "library/fileops.h"
#include "library/inspect.h"
#include "library/shelf.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/library_parts.h"
#include "views/reading_style.h"
#include "views/views.h"

#include <math.h>
#include <stdio.h>

#define WORDS_PER_MINUTE 220.0

typedef struct Field { char text[500]; } Field;
enum { F_TITLE, F_AUTHOR, F_SERIES, F_TAGS, F_COMMENT, F_NAME, FIELDS };

static Book *book;
static Field fields[FIELDS];
static UiScroll scroll;
static int renaming;

Book *book_shown(void) { return book; }

static void load(void) {
    const char *v[5] = {book->title, book->author, book->series, book->tags, book->comment};
    for (int i = 0; i < 5; i++) k_strlcpy(fields[i].text, v[i] ? v[i] : "", sizeof(fields[i].text));
    char *u = k_wide_to_utf8(path_file_name(book->path)), *dot = strrchr(u, '.');
    if (dot && dot != u) *dot = 0;
    k_strlcpy(fields[F_NAME].text, u, sizeof(fields[F_NAME].text));
    k_free(u);
}

void book_view_show(Book *b) {
    book = b;
    renaming = 0;
    scroll.y = scroll.target = 0;
    load();
    inspect_count(b);
}

/* "3 h 20 min" */
void duration_text(double seconds, char *out, size_t size) {
    char h[16], m[16];
    int min = (int)(seconds / 60 + 0.5);
    snprintf(h, sizeof(h), "%d", min / 60);
    snprintf(m, sizeof(m), "%d", min % 60);
    if (min >= 60) tr_fill(out, size, T(HOURS_MINUTES), h, m);
    else tr_fill(out, size, T(MINUTES), m, NULL);
}

void date_text(u64 t, char *out, size_t size) {
    int d = date_of(t);
    if (!t || !d) k_strlcpy(out, T(NEVER), size);
    else snprintf(out, size, "%04d-%02d-%02d", d / 10000, d / 100 % 100, d % 100);
}

/* 1234567 -> 1 234 567 */
void number_text(double v, char *out, size_t size) {
    char d[32];
    int n = snprintf(d, sizeof(d), "%.0f", v), k = 0;
    for (int i = 0; i < n && k + 2 < (int)size; i++) {
        if (i && (n - i) % 3 == 0) out[k++] = ' ';
        out[k++] = d[i];
    }
    out[k] = 0;
}

static float field(R r, float y, int i, const char *label, const char *hint, char **target) {
    ui_text(r_make(r.x, y, r.w, 22), label, FONT_SMALL, theme.muted, UI_LEFT);
    if (ui_text_field(ui_id("book.field", i), r_make(r.x, y + 22, r.w, 36), fields[i].text, sizeof(fields[i].text), hint, NULL)) book_set(target, fields[i].text);
    return y + 68;
}

static void tile(R r, const char *value, const char *label) {
    ui_fill(r, theme.surface, 12);
    R in = r_inset(r, 14, 10);
    ui_text(r_top(&in, 28), value, FONT_HEADING, theme.text, UI_LEFT);
    ui_text(in, label, FONT_SMALL, theme.muted, UI_LEFT);
}

static float numbers(R r, float y) {
    char v[8][48];
    const char *labels[8] = {T(PAGES), T(PARAGRAPHS), T(WORDS), T(LETTERS), T(TIME_TO_READ), T(TIME_READ), T(LAST_OPENED), T(ADDED_ON)};
    char ext[16];
    path_extension(book->path, ext, sizeof(ext));
    const RidaFormat *f = format_for(ext);
    if (f && (f->flags & RIDA_FORMAT_REFLOW)) labels[0] = T(SECTIONS); /* it has no pages of its own */
    const BookCounts *c = &book->counts;
    int counting = inspect_counting(book), known = c->stamp == book_stamp(book) && !counting;
    if (!known && !counting) inspect_count(book); /* another count was under way when this was shown */
    for (int i = 0; i < 5; i++) snprintf(v[i], sizeof(v[i]), counting ? "%d%%" : "...", inspect_progress());
    if (known) {
        number_text(c->pages, v[0], sizeof(v[0]));
        number_text(c->paragraphs, v[1], sizeof(v[1]));
        number_text(c->words, v[2], sizeof(v[2]));
        number_text(c->letters, v[3], sizeof(v[3]));
        double left = c->words * (1 - (double)(book->finished ? 0 : book->progress)) / WORDS_PER_MINUTE * 60;
        duration_text(left, v[4], sizeof(v[4]));
        if (c->letters < 1)
            for (int i = 1; i < 5; i++) snprintf(v[i], sizeof(v[i]), "0");
    }
    duration_text(book->seconds, v[5], sizeof(v[5]));
    date_text(book->opened, v[6], sizeof(v[6]));
    date_text(book->added, v[7], sizeof(v[7]));
    int cols = r.w > 560 ? 4 : 2;
    float w = (r.w - (float)(cols - 1) * 10) / (float)cols;
    for (int i = 0; i < 8; i++) tile(r_make(r.x + (float)(i % cols) * (w + 10), y + (float)(i / cols) * 74, w, 64), v[i], labels[i]);
    y += (float)(8 / cols) * 74 + 4;
    if (known && c->letters < 1) y += ui_text_wrap(r_make(r.x, y, r.w, 0), c->pages > 0 ? T(COUNT_NO_TEXT) : T(COUNT_FAILED), FONT_SMALL, theme.muted, 0) + 8;
    if (counting) ui.animating = 1;
    return y + 10;
}

static void file_actions(R r, float *y) {
    char *u = k_wide_to_utf8(book->path);
    ui_text(r_make(r.x, *y, r.w, 24), T(FILE_SECTION), FONT_STRONG, theme.text, UI_LEFT);
    *y += 28;
    *y += ui_text_wrap(r_make(r.x, *y, r.w, 0), u, FONT_SMALL, theme.muted, 3) + 10;
    k_free(u);
    if (renaming) {
        R row = r_make(r.x, *y, r.w, 38);
        u32 id = ui_id("book.name", 0);
        int go = ui.focus == id && ui_key(VK_RETURN, 0), stop = ui_key(VK_ESCAPE, 0);
        if (ui_button(ui_id("book.name.no", 0), r_right(&row, ui_button_width(T(CANCEL))), T(CANCEL), BTN_QUIET, 1)) stop = 1;
        r_right(&row, 6);
        if (ui_button(ui_id("book.name.ok", 0), r_right(&row, ui_button_width(T(RENAME))), T(RENAME), BTN_PRIMARY, fields[F_NAME].text[0] != 0)) go = 1;
        r_right(&row, 10);
        ui_text_field(id, row, fields[F_NAME].text, sizeof(fields[F_NAME].text), T(RENAME), NULL);
        char *name = fields[F_NAME].text, *from = name;
        while (*from == ' ') from++;
        if (go) {
            memmove(name, from, strlen(from) + 1);
            for (size_t n = strlen(name); n && name[n - 1] == ' ';) name[--n] = 0;
        }
        if (go && file_name_valid(name)) book_rename(book, name), stop = 1;
        else if (go) ui_toast(T(NAME_INVALID));
        if (stop) renaming = 0;
        *y += 52;
        return;
    }
    R row = r_make(r.x, *y, r.w, 36);
    if (ui_button(ui_id("book.rename", 0), r_left(&row, ui_button_width(T(RENAME))), T(RENAME), BTN_NORMAL, 1)) {
        load();
        renaming = 1;
        ui_focus(ui_id("book.name", 0));
    }
    r_left(&row, 8);
    if (ui_button(ui_id("book.move", 0), r_left(&row, ui_button_width(T(MOVE))), T(MOVE), BTN_NORMAL, 1)) moving_set(&book, 1), app_browse(BROWSE_MOVE);
    r_left(&row, 8);
    if (ui_button(ui_id("book.where", 0), r_left(&row, ui_button_width(T(SHOW_FOLDER))), T(SHOW_FOLDER), BTN_NORMAL, 1)) show_in_folder(book->path);
    r_left(&row, 8);
    if (ui_button(ui_id("book.collect", 0), r_left(&row, ui_button_width(T(COLLECTION_ADD))), T(COLLECTION_ADD), BTN_NORMAL, 1)) library_collect(book, ui.mx, ui.my);
    *y += 44;
    row = r_make(r.x, *y, r.w, 36);
    float over;
    R del = r_left(&row, ui_button_width(T(DELETE_IT)) + 14);
    if (ui_click(ui_id("book.delete", 0), del, &over)) books_delete(&book, 1);
    ui_fill(del, ui_alpha(theme.danger, 0.12f + 0.12f * over), 9);
    ui_icon(r_left(&del, 38), ICON_TRASH, 17, theme.danger);
    ui_text(del, T(DELETE_IT), FONT_STRONG, theme.danger, UI_LEFT);
    *y += 52;
}

void book_draw(R r) {
    char title[300], label[64], s[96];
    if (!book || book->trashed || book->deleted) {
        app_go(VIEW_LIBRARY);
        return;
    }
    const LibItem *it = shelf_item(book);
    u32 id = ui_id("book.scroll", 0);
    ui_scroll_begin(id, r, &scroll);
    R in = r_center(r, K_MIN(r.w - 56, 960), r.h);
    float y = r.y + 20 - scroll.y, start = y;
    if (ui_icon_button(ui_id("book.back", 0), r_make(in.x - 6, y, 38, 38), ICON_BACK, T(BACK), 0) || (!renaming && ui_key(VK_ESCAPE, 0))) app_go(VIEW_LIBRARY);
    y += 52;

    /* the cover, and what is done with it */
    float cw = K_MIN(230, in.w * 0.3f), ch = floorf(cw * 1.42f), cy = y;
    int failed;
    R left = r_left(&in, cw), cover = r_make(left.x, cy, cw, ch);
    r_left(&in, 34);
    GfxTexture *t = cover_get(it, (int)(cw * ui.scale), (int)(ch * ui.scale), &failed);
    ui_shadow(r_inset(cover, 4, 4), 8, 18, 0.35f);
    ui_fill(cover, theme.raised, 8);
    if (t) {
        float th = K_MIN(cw * (float)t->h / (float)t->w, ch);
        if (th > ch * 0.96f) th = ch;
        ui_image(r_make(cover.x, cover.y + (ch - th) / 2, cw, th), t, th < ch - 1 ? 0 : 8, 1);
    } else {
        ui_icon(cover, ICON_FILE, 44, theme.muted);
    }
    cy += ch + 14;
    if (ui_button(ui_id("book.read", 0), r_make(left.x, cy, cw, 40), book->progress > 0 && !book->finished ? T(CONTINUE_READING) : T(READ), BTN_PRIMARY, 1)) {
        ui_scroll_end(id, r, &scroll, scroll.content);
        app_open_document(book->path);
        return;
    }
    cy += 50;
    int fav = book->favorite, fin = book->finished != 0;
    R row = r_make(left.x, cy, cw, 34);
    if (ui_toggle(ui_id("book.fav", 0), r_right(&row, 48), &fav)) book->favorite = fav, books_changed();
    ui_text(row, T(FAVORITE), FONT_BODY, theme.text, UI_LEFT);
    row = r_make(left.x, cy + 38, cw, 34);
    if (ui_toggle(ui_id("book.fin", 0), r_right(&row, 48), &fin)) book->finished = fin ? time_now() : 0, books_changed();
    ui_text(row, T(FINISHED_MARK), FONT_BODY, theme.text, UI_LEFT);
    cy += 84;
    if (book->opened) {
        ui_progress(r_make(left.x, cy, cw, 5), book->finished ? 1 : book->progress);
        snprintf(s, sizeof(s), "%d%%", (int)((book->finished ? 1 : book->progress) * 100 + 0.5f));
        ui_text(r_make(left.x, cy + 8, cw, 20), s, FONT_SMALL, theme.muted, UI_LEFT);
        cy += 36;
    }

    book_title(book, title, sizeof(title));
    y += ui_text_wrap(r_make(in.x, y - 4, in.w, 0), title, FONT_TITLE, theme.text, 3);
    format_label(it->ext, label, sizeof(label));
    double mb = (double)book->size / 1048576;
    snprintf(s, sizeof(s), mb < 1 ? "%s   %.0f KB" : "%s   %.1f MB", label, mb < 1 ? mb * 1024 : mb);
    if (book->file_date && strlen(book->file_date) >= 4) snprintf(s + strlen(s), sizeof(s) - strlen(s), "   %.4s", book->file_date);
    ui_text(r_make(in.x, y, in.w, 26), s, FONT_BODY, theme.muted, UI_LEFT);
    y += 42;
    y = numbers(in, y);

    ui_text(r_make(in.x, y, in.w, 24), T(DETAILS), FONT_STRONG, theme.text, UI_LEFT);
    y += 26;
    y += ui_text_wrap(r_make(in.x, y, in.w, 0), T(DETAILS_HINT), FONT_SMALL, theme.muted, 0) + 10;
    char *mine = book->title;
    book->title = NULL; /* what it would be called if nobody had changed it */
    book_title(book, title, sizeof(title));
    book->title = mine;
    y = field(in, y, F_TITLE, T(TITLE), title, &book->title);
    y = field(in, y, F_AUTHOR, T(AUTHOR), book->file_author ? book->file_author : "", &book->author);
    y = field(in, y, F_SERIES, T(SERIES), book->file_series ? book->file_series : "", &book->series);
    y = field(in, y, F_TAGS, T(TAGS), T(TAGS_HINT), &book->tags);
    y = field(in, y, F_COMMENT, T(COMMENT), "", &book->comment);
    y += 8;
    file_actions(in, &y);
    ui_scroll_end(id, r, &scroll, K_MAX(y, cy) - start + 40);
}
