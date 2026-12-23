# Extensions

An extension is a DLL that exports one function. The whole interface is in
[`sdk/include/rida/extension.h`](../sdk/include/rida/extension.h), which is
commented; `plugins/extensions` has complete examples. This is the guide; every
function, one by one, is in the [reference](api-extensions.md).

```c
#include "rida/extension.h"

static const RidaApp *app;

static void hello(void *user) {
    (void)user;
    app->notify(app->ctx, "Hello");
}

static int load(const RidaApp *a) {
    static const RidaCommand c = {"hello", "Say hello", RIDA_PLACE_MENU, 'H', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, hello, NULL};
    app = a;
    app->add_command(app->ctx, &c);
    return 1;
}

static void unload(void) {}

static int event(const RidaEvent *e) {
    if (e->type == RIDA_EVENT_DOCUMENT_OPENED) app->log(app->ctx, e->title);
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "hello", "1.0.0", load, unload, event};
    return abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
```

Put it in `plugins/extensions/hello/src/hello.c` with a `plugin.json` beside
`src`, and `build.bat hello` builds it.

## What it can do

- **React**: a document opened, closed, moved or changed on disk; page, selection, zoom,
  theme, language or layout changed; a link or a key pressed. For the last two, return 1
  to keep the app from handling them.
- **Add commands**, with a shortcut, to the menu, to the bar over selected text or
  to the lower bar of the reader.
- **Add views**: a tab in the side panel, a page in the main navigation, its
  section in Settings, or a small panel floating over the document. A view describes
  its controls and the app draws them, so it matches every theme.
- **Draw over the pages**, and take the mouse there.
- **Remember places** that stay on the same words when the font, the window or
  the pages change.
- **Read** the document's text, page, selection, title and author, and open another
  one at an exact place.
- **Keep** its own settings, and files in a folder of its own.

`plugins/extensions` has three to learn from: `notes` (a bit of everything),
`quotes` (a page with columns, a floating panel) and `draw` (layers, drawing tools).

## Older versions of the app

Functions are only ever added at the end of `RidaApp`, `RidaUi` and the other
structures with `struct_size`. Everything after the "since 1.1" marks needs a
check; one is enough for all of them, when loading:

```c
if (!RIDA_HAS(a, data_dir)) {
    a->notify(a->ctx, "Hello needs a newer version of the reader");
    return 0;
}
```

An extension built against an older header keeps working as it is.

## Commands with an icon

```c
app->add_command(app->ctx, &c);
app->set_command_icon(app->ctx, "hello", "M5 12h14M12 5v14");
app->set_command_state(app->ctx, "hello", 1); /* shown as selected */
```

With an icon the title becomes a tip. `RIDA_PLACE_READER` needs one. In a narrow
window those of the reader's bar that do not fit are left out, so give the
command a shortcut or another place too.

## Views

Controls go from top to bottom, and `width` tells how much room there is.

| | |
|---|---|
| `row_begin(widths, n)` ... `row_end` | side by side; a width of 0 takes what is left; `NULL, 0` = each as wide as it needs |
| `columns_begin(widths, n)`, `column_next`, `columns_end` | several flows side by side |
| `scroll_begin(id, height)` ... `scroll_end` | a part that scrolls by itself; height 0 = to the bottom |
| `group_begin` ... `group_end` | a container, told apart by its tone; `group_color` puts a mark on it |
| `text_area` | several lines, with selection, clipboard and undo |
| `passage` | text that wraps and can be pressed |
| `icon_button`, `slider`, `color`, `choice`, `toggle`, `number`, `list_item`, `button`, `text_field` | |
| `key`, `focus` | keys of the view, and where the keyboard goes |

Whatever a control does happens in the middle of describing the view. Anything
that opens a dialog, or that takes long, goes in `app->post` or `run_async`.

A **floating** view is shown with `show_floating`, beside the selection, a point
of a page or a side of the window. Esc or pressing elsewhere closes it, and then
`RIDA_EVENT_VIEW_CLOSED` arrives with its id. With `stays`, only Esc or
`hide_view` do.

## Layers

```c
static void draw(void *user, const RidaPaint *p) {
    if (p->page == 0) p->rect(p->ctx, 100, 100, 200, 40, 4, 0x40FFD050);
}
static int pointer(void *user, RidaPointer *p) { return 0; }

const RidaLayer l = {sizeof(l), "mine", draw, pointer, NULL};
app->add_layer(app->ctx, &l);
```

`draw` is called for each page on the screen every time the window is drawn. It
only describes: what has not changed is not painted again. Everything is in page
units (1/96 inch from its corner), whatever the zoom, and is clipped to the page.

Give each stroke a `key` that changes only when its points do, and its `box`. Then
thousands of them cost almost nothing, because their points are not even read.

`pointer` gets the mouse over the pages. Return 1 on `RIDA_POINTER_HOVER` when
something of yours is under it, and then on `RIDA_POINTER_CLICK` to act. Presses
still select text, unless you take them on `RIDA_POINTER_DOWN`. For a mode where
all of them are yours, use `capture_pointer`; Esc leaves it and you get
`RIDA_POINTER_END`.

## Places

In a book that adapts, page 3 is another text after changing the font. A
`RidaAnchor` remembers the character instead:

```c
RidaAnchor a;
if (app->anchor_make(app->ctx, page, x, y, &a)) save(&a);     /* all its fields */
...
RidaPlace at;
if (app->anchor_find(app->ctx, &a, &at)) draw_at(at.page, at.x, at.y, at.scale);
```

Both return 0 while the text of that page is not ready: ask again the next time
you draw. `anchor_page` is cheap, so filter with it before `anchor_find`.
`RIDA_EVENT_LAYOUT_CHANGED` says that places have moved; `RidaPaint.layout` changes
at the same time.

To write a place for people to read use `place_label`: "12", or "34%" in books that
have no pages. `document_open_at` opens a document there.

## Files

`data_dir` is a folder for the extension, outside of the one it is installed in:
neither updating nor removing it deletes what is there. Write what the reader
makes at once and safely (to another file and then renamed, or adding lines), keep
a copy of what you cannot read instead of writing over it, and say so.

A document can be renamed or moved: `RIDA_EVENT_DOCUMENT_MOVED` has the path it had in
`text`. Never write to the documents.

## Threads

The app *calls* an extension on the thread of the interface: `load`, `event`,
commands, views and layers. That is what lets a view be described with plain
calls, without locks. It is not where your work has to be done. You have as many
threads as you want:

- **`run_async(work, done, user)`** runs `work` on one of the threads of the app and
  then `done` back on the interface. Call it several times and they run at the same
  time, as many as the computer has room for.
- **Threads of your own** (`CreateThread`, a pool, whatever you like) are fine too.
  When there is something to show, call `post` from them.

What `work` does cannot touch the app, except `log` and `post`. So copy what you
need before, and show the result after. This counts the words of four texts at once:

```c
typedef struct Part { char *text; int words; } Part;
static int left, total;

static void count(void *user) { /* on another thread; four of them at once */
    Part *p = user;
    for (const char *s = p->text; *s; s++) p->words += *s != ' ' && (s[1] == ' ' || !s[1]);
}

static void counted(void *user) { /* on the interface, one after another: no lock needed */
    Part *p = user;
    char s[64];
    total += p->words;
    free(p->text);
    free(p);
    if (--left) return;
    snprintf(s, sizeof(s), "%d words", total);
    app->notify(app->ctx, s);
}

static void start(Part *parts[4]) {
    left = 4, total = 0;
    for (int i = 0; i < 4; i++) app->run_async(app->ctx, count, counted, parts[i]);
}
```

### If an extension is slow anyway

The app measures every call it makes to an extension:

- One that holds the window more than 100 ms is noted in `rida.log`. If it happens
  three times, or once for a whole second, the reader is told which extension it is,
  and Add-ons shows for how long.
- If a call does not return in 4 seconds, the reader can close Rīdā and open it the
  next time without that extension.
- If the app crashes inside a call to an extension, that extension is off the next
  time.

An extension is code inside the program, so this cannot *prevent* a slow call from
holding the window; it makes it brief, visible and easy to get out of.

## Rules

- Nothing slow on the thread of the interface: see [Threads](#threads).
- Icons are SVG paths in a 24x24 box, drawn as 1.6 strokes. Never characters.
- Deleting something the reader made can always be undone, or is asked first.
- An extension has the same rights as the app. Yours will be read before it is
  accepted: no obfuscated code, no binaries, and say in the README what it sends
  over the network, if anything.
