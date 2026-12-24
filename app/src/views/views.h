/* The screens of the app and moving between them. */
#ifndef APP_VIEWS_H
#define APP_VIEWS_H

#include "addons/addons.h"
#include "library/books.h"
#include "ui/ui.h"

typedef enum { VIEW_LIBRARY, VIEW_READER, VIEW_ADDONS, VIEW_SETTINGS, VIEW_BROWSER, VIEW_EXTENSION, VIEW_BOOK } ViewId;

typedef enum { BROWSE_DOCUMENT, BROWSE_LIBRARY, BROWSE_FONT, BROWSE_MOVE, BROWSE_PLACE } BrowseMode; /* LIBRARY, MOVE and PLACE choose a folder */

void app_frame(void);
void app_go(ViewId v);
ViewId app_view(void);
void app_show_ai(void); /* its settings */
void settings_show_ai(void);
void settings_show_program(void);
void app_open_document(const wchar_t *path);
void app_browse(BrowseMode mode);
void app_browse_end(void); /* back to where it was called from */
void app_show_book(Book *b);
void app_show_addons(AddonKind kind);
void app_show_updates(void);

/* setup.c: first run */
int setup_needed(void);
void setup_draw(R r); /* calls app_setup_finished when done */
void app_setup_finished(void);

void library_draw(R r);
void browser_draw(R r);
void browser_start(BrowseMode mode);
void stats_draw(R r);
void book_draw(R r);
void book_view_show(Book *b);
Book *book_shown(void);
void addons_draw(R r);
void addons_show_kind(AddonKind kind);
void addons_show_updates(void); /* those with a newer version */
void settings_draw(R r);

/* Shared pieces */
/* Sheet, light, arrangement and, if asked, lettering. Returns the new y. */
float style_controls(R r, float y, int letters);
void duration_text(double seconds, char *out, size_t size);
void date_text(u64 time, char *out, size_t size);
void number_text(double v, char *out, size_t size);
void theme_preview(R r, const u32 colors[5]);
const char *kind_name(AddonKind k);
/* Renders Markdown from r's corner; returns its height. */
float markdown_draw(R r, const char *text, const char *base_url);
/* What somebody says: no images, and the ends of line are kept. PLAIN: as it is
 * written, but for the formulas. `id` is another one for each text. */
enum { MD_CHAT = 1, MD_PLAIN = 2 };
float markdown_say(R r, const char *text, int how, u32 id);
float markdown_measure(float width, const char *text, int how);
struct TexDoubt;
/* The formulas in it that are not shown for certain (kit/tex.h). How many. */
int markdown_doubts(const char *s, void (*fn)(void *user, const char *tex, size_t n, const struct TexDoubt *t), void *user);
char *markdown_flat(const char *text); /* without its marks; free with k_free */

#endif
