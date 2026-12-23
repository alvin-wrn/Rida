/* What the right button offers over the page. */
#include "addons/extensions.h"
#include "ai/ai.h"
#include "core/i18n.h"
#include "core/websearch.h"
#include "platform/shell.h"
#include "ui/icon.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"
#include "views/views.h"

#include <stdio.h>

enum { M_COPY = 1, M_FIND_THIS, M_WEB, M_HIGHLIGHT, M_LINK_COPY, M_HL_EDIT, M_HL_COPY, M_HL_REMOVE, M_BACK, M_FORWARD, M_MARK, M_FIND, M_ALL, M_PANEL, M_STYLE, M_FULL, M_DETAILS, M_FOLDER, M_ASK, M_ASK_REGION, M_ASK_PAGE, M_EXTENSION };

static char link[1024];
static int over; /* highlight under the pointer, -1 */
static u32 serial;
static ExtCommand ext[8];

static void find_this(void) {
    char *s = reader_selection();
    for (char *p = s; *p; p++)
        if (*p == '\n' || *p == '\r') *p = ' ';
    k_strlcpy(rd.find, s, sizeof(rd.find));
    k_free(s);
    rd.find_open = 1;
    rd.find_at = ui.time;
}

static void chosen(int id, void *user) {
    (void)user;
    if (!rd.doc || !rd.book || serial != rd.serial) return; /* it was closed meanwhile */
    int mark = over >= 0 && over < rd.book->nhighlights;
    switch (id) {
    case M_COPY: reader_copy(); break;
    case M_FIND_THIS: find_this(); break;
    case M_WEB: {
        char *s = reader_selection();
        web_open(web_rule_for(s), s);
        k_free(s);
        break;
    }
    case M_HIGHLIGHT: reader_highlight(-1); break;
    case M_LINK_COPY:
        clipboard_set(link);
        ui_toast(T(COPIED));
        break;
    case M_HL_EDIT: if (mark) rd.editing = over; break;
    case M_HL_COPY:
        if (mark && rd.book->highlights[over].text) clipboard_set(rd.book->highlights[over].text), ui_toast(T(COPIED));
        break;
    case M_HL_REMOVE: if (mark) reader_highlight_remove(over); break;
    case M_ASK: reader_ask(); break;
    case M_ASK_REGION: reader_region_start(); break;
    case M_ASK_PAGE: reader_ask_page(); break;
    case M_BACK: reader_return(); break;
    case M_FORWARD: reader_forward(); break;
    case M_MARK: reader_bookmark_toggle(); break;
    case M_FIND: reader_find_open(); break;
    case M_ALL: reader_select_all(); break;
    case M_PANEL: rd.sidebar = rd.quiet || !rd.sidebar, rd.quiet = 0; break;
    case M_STYLE: rd.style_open = rd.quiet || !rd.style_open, rd.quiet = 0; break;
    case M_FULL: reader_full_screen(); break;
    case M_DETAILS: app_show_book(rd.book); break;
    case M_FOLDER: show_in_folder(rd.path); break;
    default:
        if (id >= M_EXTENSION && id - M_EXTENSION < K_COUNT(ext)) extension_run(ext[id - M_EXTENSION]);
    }
}

void reader_menu(int highlight, const char *uri) {
    UiMenuItem v[40];
    int n = 0;
    memset(v, 0, sizeof(v));
#define ITEM(i, pic, text, key) (v[n].id = (i), v[n].icon = (pic), v[n].label = (text), v[n].keys = (key), &v[n++])
    over = highlight;
    serial = rd.serial;
    k_strlcpy(link, uri ? uri : "", sizeof(link));
    if (rd.has_selection) {
        if (reader_can_ask()) ITEM(M_ASK, ICON_COMPANION, T(AI_ASK_THIS), "Ctrl+E");
        int extra = extension_commands(RIDA_PLACE_SELECTION, ext, K_COUNT(ext));
        ITEM(M_COPY, ICON_COPY, T(COPY), "Ctrl+C");
        ITEM(M_HIGHLIGHT, ICON_HIGHLIGHT, T(HIGHLIGHT), NULL);
        for (int i = 0; i < extra; i++) ITEM(M_EXTENSION + i, ext[i].icon ? ext[i].icon : ICON_EXTENSION, ext[i].title, NULL);
        ITEM(M_FIND_THIS, ICON_SEARCH, T(FIND), NULL);
        ITEM(M_WEB, ICON_LANGUAGE, T(SEARCH_WEB), NULL);
    } else if (highlight >= 0) {
        ITEM(M_HL_EDIT, ICON_EDIT, T(HIGHLIGHT_EDIT), NULL);
        ITEM(M_HL_COPY, ICON_COPY, T(COPY), NULL);
        ITEM(M_HL_REMOVE, ICON_TRASH, T(HIGHLIGHT_REMOVE), NULL)->danger = 1;
    }
    if (*link) ITEM(M_LINK_COPY, ICON_COPY, T(LINK_COPY), NULL)->gap = 1;
    if (ai_on()) ITEM(M_ASK_REGION, ICON_REGION, ai_level() == AI_PART ? T(AI_ASK_REGION) : T(AI_SHOW_REGION), rd.has_selection ? NULL : "Ctrl+E")->gap = rd.has_selection || highlight >= 0;
    if (reader_can_ask()) ITEM(M_ASK_PAGE, ICON_COMPANION, T(AI_ASK_PAGE), NULL);
    int group = n;
    if (reader_can_return()) ITEM(M_BACK, ICON_RETURN, T(GO_BACK), "Alt+\xE2\x86\x90");
    if (reader_can_forward()) ITEM(M_FORWARD, ICON_FORWARD, T(GO_FORWARD), "Alt+\xE2\x86\x92");
    int marked = reader_bookmark_here() >= 0;
    ITEM(M_MARK, ICON_BOOKMARK, marked ? T(BOOKMARK_REMOVE) : T(BOOKMARK_ADD), "Ctrl+D");
    if (!rd.has_selection) ITEM(M_FIND, ICON_SEARCH, T(FIND), "Ctrl+F");
    ITEM(M_ALL, ICON_SELECT, T(SELECT_ALL), "Ctrl+A");
    v[group].gap = 1;
    ITEM(M_PANEL, ICON_CONTENTS, T(SIDE_PANEL), "Ctrl+B")->gap = 1;
    ITEM(M_STYLE, ICON_TEXT, T(READING_STYLE), "Ctrl+T");
    ITEM(M_FULL, ICON_FULLSCREEN, T(FULLSCREEN), "F11");
    ITEM(M_DETAILS, ICON_INFO, T(DETAILS), NULL)->gap = 1;
    ITEM(M_FOLDER, ICON_FOLDER, T(SHOW_FOLDER), NULL);
#undef ITEM
    ui_menu(ui.mx, ui.my, v, n, chosen, NULL);
}
