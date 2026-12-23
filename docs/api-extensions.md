# Extension API reference

Everything an extension can use, from
[`sdk/include/rida/extension.h`](../sdk/include/rida/extension.h). To learn it from
the beginning, start with [extensions](extensions.md).

Every function takes the `ctx` of its table first: `app->notify(app->ctx, "Hi")`,
`ui->text(ui->ctx, "Hi")`. It is left out below. Strings are UTF-8 and paths UTF-16.
What is marked **1.1** needs the [check](extensions.md#older-versions-of-the-app).

[Life of an extension](#life-of-an-extension) ·
[Events](#events) ·
[Commands](#commands) ·
[Documents](#documents) ·
[Places](#places) ·
[Views](#views) ·
[Controls](#controls) ·
[Layers](#layers) ·
[Storage](#storage) ·
[Threads](#threads) ·
[The rest](#the-rest) ·
[Limits](#limits)

## Life of an extension

`rida_extension_entry(host_abi)` returns a `RidaExtension`, or `NULL` if it cannot
work with that ABI.

| Field | |
|---|---|
| `abi`, `struct_size` | `RIDA_EXTENSION_ABI`, `sizeof(RidaExtension)` |
| `id` | the one in `plugin.json`; if they differ it is not loaded |
| `version` | the one in `plugin.json` |
| `load(app)` | add commands, views and layers here. Return 0 to refuse. `app` is good until `unload` returns |
| `unload()` | when it is turned off, removed or updated, and when the app closes. Save here; commands, views, layers and calls that were waiting are removed for you |
| `event(e)` | see below. May be `NULL` |

After `unload` the DLL stays in memory until the app closes, and `load` may be called
again: put your variables back to their first values there.

## Events

`RidaEvent` has the same fields for all of them. Those that do not apply are 0 or
`NULL`, and strings are only good during the call.

| `RIDA_EVENT_` | When | Fields |
|---|---|---|
| `APP_READY` | the window is shown | |
| `APP_CLOSING` | the app is about to close | |
| `DOCUMENT_OPENED` | | `path`, `title`, `page_count` |
| `DOCUMENT_CLOSED` | | `path` |
| `DOCUMENT_CHANGED` | another program modified it, and it was read again | `path` |
| `DOCUMENT_MOVED` | renamed or moved | `path` new, `text` old |
| `PAGE_CHANGED` | | `page`, `page_count` |
| `SELECTION_CHANGED` | | `text` (empty: nothing selected), `page` |
| `ZOOM_CHANGED` | | `value` |
| `LAYOUT_CHANGED` **1.1** | text went to other places | |
| `THEME_CHANGED` | | `text`: id of the theme |
| `LANGUAGE_CHANGED` | add your commands and views again with the new texts | `text`: id of the language |
| `LIBRARY_CHANGED` | files appeared, went or changed | |
| `LINK_ACTIVATED` | a link to the outside was pressed. Return 1 to handle it yourself | `text`: address |
| `KEY` | a key nobody has used. Return 1 to use it | `key`, `modifiers` |
| `VIEW_CLOSED` **1.1** | the reader closed a floating view of yours | `text`: its id |

Pages are counted from 0. Ignore events you do not know: there will be more.

## Commands

| | |
|---|---|
| `add_command(command)` | an id that exists is replaced, and keeps its place, icon and state |
| `remove_command(id)` | |
| `set_command_icon(id, svg)` **1.1** | drawn with the icon, and the title as a tip |
| `set_command_state(id, selected)` **1.1** | shown as selected |

`RidaCommand`: `id`, `title`, `places`, `key` and `modifiers` for the shortcut (0 =
none), `run(user)`, `user`.

| `places`, one or several | |
|---|---|
| `RIDA_PLACE_MENU` | beside the main navigation |
| `RIDA_PLACE_SELECTION` | the bar over selected text |
| `RIDA_PLACE_READER` | the lower bar of the reader; needs an icon |

With 0 it is only a shortcut. Shortcuts without Ctrl or Alt do not work while
someone is writing, except the function keys.

## Documents

| | |
|---|---|
| `document_open(path)` | |
| `document_open_at(path, anchor)` **1.1** | opens it, or uses it if it is open, and goes to that place |
| `document_path()` | `NULL` if there is none |
| `document_info(key, buf, size)` **1.1** | `"title"`, `"author"`, `"series"` as the reader corrected them, or `"format"` |
| `page_current()`, `page_count()`, `page_go(page)` | |
| `selection_text(buf, size)` | |
| `page_text(page, buf, size)` | |

Those that write text put at most `size` bytes, always terminated, and return how
long the whole text is. To get all of it, ask twice:

```c
int n = app->page_text(app->ctx, page, NULL, 0);
char *s = malloc((size_t)n + 1);
app->page_text(app->ctx, page, s, n + 1);
```

In a book that adapts, a "page" is a whole chapter.

## Places

All **1.1**. They return 0 while the text of that page is still being read: ask again
the next time you draw.

| | |
|---|---|
| `anchor_make(page, x, y, out)` | the place that is now at that point |
| `anchor_find(anchor, out)` | where it is now: `page`, `x`, `y`, and `scale`, how much bigger the text is |
| `anchor_page(anchor)` | only the page, -1 if not known. Cheap |
| `selection_anchor(start, end)` | the two ends of the selection; `end` may be `NULL` |
| `view_anchor(out)` | the top of what is on the screen |
| `place_label(anchor, buf, size)` | `12`, or `34%` in books without pages |

Save all the fields of a `RidaAnchor` as they are. `anchor_find` may change them, to
bring them up to date with the present layout.

## Views

| | |
|---|---|
| `add_view(view)` | an id that exists is replaced |
| `remove_view(id)` | |
| `show_view(id)` | goes to it; a floating one appears beside the selection |
| `show_floating(id, how)` **1.1** | see `RidaFloating` |
| `hide_view(id)` **1.1** | only for floating ones |
| `redraw()` | what a view shows has changed |

`RidaView`: `id`, `title`, `place`, `icon`, `build(user, ui)`, `user`.

| `place` | |
|---|---|
| `RIDA_VIEW_SIDEBAR` | a tab in the side panel of the reader |
| `RIDA_VIEW_SETTINGS` | its section in Settings > Extensions |
| `RIDA_VIEW_PAGE` | a page in the main navigation |
| `RIDA_VIEW_FLOATING` **1.1** | a panel over the document |

`RidaFloating`: `struct_size`; `where`, one of `RIDA_FLOAT_SELECTION`, `_POINT`,
`_TOP`, `_LEFT`, `_RIGHT`; `page`, `x`, `y` for `_POINT`, in page units; `width`, 0 =
320; `stays`, so that pressing elsewhere does not close it.

## Controls

`build` runs each time the view is drawn. The functions with a value return 1 when
the reader has just changed it. The label is what tells one control from another:
write `"Delete##3"` when there are several alike, and only `Delete` is shown.

| Text | |
|---|---|
| `heading(text)`, `text(text)`, `muted(text)` | the last two wrap |
| `passage(id, text, max_lines)` **1.1** | wraps, and returns 1 when it is pressed |

| Controls | |
|---|---|
| `button(label)` | |
| `icon_button(id, svg, tip, selected)` **1.1** | |
| `list_item(title, detail, selected)` | |
| `toggle(label, &on)` | |
| `choice(label, options, count, &index)` | |
| `number(label, &value, min, max, step)` | |
| `slider(label, &value, min, max)` **1.1** | |
| `color(label, argb, count, &index)` | a strip of colours |
| `text_field(label, buf, size)` | one line |
| `text_area(label, buf, size, lines)` **1.1** | grows up to three times `lines`, then scrolls |

| Order | |
|---|---|
| `group_begin()`, `group_end()` | a container |
| `group_color(argb)` **1.1** | a mark at the left of the group that is open |
| `space(height)` | |
| `row_begin(widths, count)`, `row_end()` **1.1** | side by side |
| `columns_begin(widths, count)`, `column_next()`, `columns_end()` **1.1** | several flows; not one inside another |
| `scroll_begin(id, height)`, `scroll_end()` **1.1** | scrolls by itself; not one inside another |

| Keyboard **1.1** | |
|---|---|
| `key(key, modifiers)` | 1 if it was pressed, and nobody else gets it |
| `focus(label)` | puts the caret in that field |

`ui->width` and `ui->height` (**1.1**) say how much room there is.

## Layers

All **1.1**.

| | |
|---|---|
| `add_layer(layer)`, `remove_layer(id)` | |
| `capture_pointer(id, on)` | every press on a page is for that layer until Esc |

`RidaLayer`: `struct_size`, `id`, `draw(user, paint)`, `pointer(user, p)` or `NULL`,
`user`.

**`RidaPaint`** has `page`, its `width` and `height`, the part that is seen (`x0`, `y0`,
`x1`, `y1`), `zoom`, the colour of the `paper`, and `layout`, a number that changes when
text moves. It draws with:

| | |
|---|---|
| `stroke(stroke)` | a line with round ends |
| `rect(x, y, w, h, radius, argb)` | below the strokes |
| `icon(svg, x, y, size, argb)` | centred; does not grow with the zoom |
| `text(x, y, w, h, utf8, argb)` | one line, cut if it does not fit |

**`RidaStroke`**: `points` and `count`, each with `x`, `y` and `w`, the width there (1 =
the one of the stroke); `argb`; `width`; `x`, `y`, `scale`, to move and enlarge all of
it; `flags`, `RIDA_STROKE_SMOOTH` and `RIDA_STROKE_CLOSED`; `key` and `box`, which make
thousands of them cheap.

**`RidaPointer`**: `type`, `page`, `x`, `y`, `zoom`, `modifiers`, `clicks`. You may
answer with a `cursor` and a `tip`.

| `RIDA_POINTER_` | Return 1 |
|---|---|
| `HOVER` | something of yours is there. `page` is -1 when it leaves |
| `DOWN` | to take the press: `MOVE` and then `UP` or `CANCEL` follow |
| `CLICK` | you have dealt with it. It comes when nobody took the press |
| `END` | the capture is over |

## Storage

| | |
|---|---|
| `setting_get(key, buf, size)` | returns the length, -1 if it was never set |
| `setting_set(key, value)` | `NULL` removes it |
| `data_dir()` **1.1** | a folder for your files, which is created if needed |

Settings are for a few short values and nobody else sees yours. Everything the
reader makes goes in files.

## Threads

The app calls your functions on the UI thread, and everything here has to be called
from it, except `log` and `post`. Your work can be on as many threads as you want:
[the guide](extensions.md#threads) explains how, with an example, and what happens to
an extension that holds the window.

| | |
|---|---|
| `run_async(work, done, user)` | `work` on another thread, then `done` on the UI thread. Several calls run at the same time, and may end in any order. `done` may be `NULL` |
| `post(fn, user)` | on the UI thread, as soon as possible, from any thread |
| `post_later(milliseconds, fn, user)` **1.1** | once. Dropped if the extension is unloaded before |

`run_async` may end after `unload`: `done` must not assume that it is still loaded.

## The rest

| | |
|---|---|
| `log(text)` | to `rida.log`, with the id in front |
| `notify(text)` | a small message at the bottom of the window |
| `language()` | `"en"`, `"es"`... |
| `theme_color(name, &argb)` | one of [these](themes-and-languages.md#a-theme); returns 0 if there is no such name |
| `clipboard_set(text)` | |

Icons are the `d` of an SVG path in a 24x24 box, drawn as a line 1.6 thick. Colours
are `0xAARRGGBB`.

## Limits

For each extension: 32 commands, 16 views, 8 layers. In a view: 16 controls in a row
and 6 columns. What goes beyond is ignored.
