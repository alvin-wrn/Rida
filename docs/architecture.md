# How Rīdā is organised

```
kit/        what everything else stands on: memory, files, zip, images, fonts, drawing
sdk/        the two headers a plugin needs
app/        the program: window, interface, library, reader, store
plugins/    formats, themes, languages, extensions; one folder each
  shared/   code used by several formats: image codecs, HTML and CSS
tools/      programs used while developing
tests/      programs that check the rest
```

`build.c` finds sources by looking in the folders. Adding a file or a plugin
needs no change anywhere.

## Threads

The UI thread builds the interface and hands it to the GPU. It never reads a
document or the network: that is a job (`core/jobs.h`) with a function for the
worker and another that gets the result back on the UI thread. There are three
priorities, and the lowest never takes every worker, so that covers or a search
cannot delay the page being read.

## Drawing

The interface is described again every frame (`ui/ui.h`) as a list of
rectangles. `render/damage.c` compares the list with the last one and only the
part that changed is drawn; if nothing changed, nothing is. No timer runs while
nothing moves.

`render/gfx.c` chooses who draws: Direct3D 11 on one of the cards, or the
processor. It can change at any time. All textures then disappear, and whoever
keeps one compares `gfx_generation()` to know that it must be made again.

Pages are cut in 512 pixel tiles (`doc/tiles.c`). Only the visible ones are asked
for, plus what comes next once those are ready. Requests nobody wants any more
are cancelled.

## What extensions add to the pages

`views/reader_layers.c` calls the layers of the extensions for every visible page
and gives them the mouse; `reader_float.c` places their floating panels. Rectangles
and icons go in the list of the interface like everything else. Strokes are
painted by `render/ink.c`, on workers, in 256 pixel tiles that are kept while the
strokes of that tile are the same, so both back ends show the same and a page with
thousands of them costs as much as one with none. The stroke being drawn is
painted apart until it ends.

A place in a document that adapts is kept as a character (`reader_anchor.c`): the
page and how many characters come before, blanks excluded, as highlights do.
Formats that share out their text again, like DOCX, also count from the start of
the document.

`addons/guard.c` is around every call to an extension: it measures them, and a thread of
its own notices the one that does not return. `addons/ext_api.c` has the functions offered to extensions and `addons/ext_ui.c` the
controls of their views.

## Pages that are not laid out yet

A chapter of an EPUB is laid out when it is reached; until then its height is a
guess. Whatever goes to a place (search, links, contents, the saved position)
sets a goal (`reader_go`) that is computed again when the chapter is ready.
Search reads text straight from the plugin, on workers, and never depends on
what has been shown.

## What is stored

Everything is in `%APPDATA%\Rida`: `settings.json`, `books.json` (positions,
bookmarks, highlights, corrected titles, reading time), `addons/` unless another folder was
chosen (`addons/place.c`), `fonts/`,
`extensions/` (what each extension writes, kept when it is removed) and `rida.log`. The content of documents is never modified. `Rida.exe --data FOLDER`
uses another folder, and `--catalog FOLDER` reads the store from disk.

## New versions of the program

Each release has, beside `Rida.exe`, an `app.json` with its version, address and
SHA-256, written by `.github/workflows/release.yml`. `app/src/program/program.c` reads the
one of the last release, downloads the program if it is newer and compares the hash.
`release.c` then renames the file in use, which Windows allows although it is running, and
gives its name to the new one; if anything fails, the present one is left as it was. The
renamed one is deleted the next time. The hash protects against a damaged download;
who can publish in the repository is who can update the program.

To publish: raise the version in `app/src/app_version.h`, the only place where it is
written, and push the tag with that number (`v` and the version). The workflow refuses if
they are not the same. To try it without publishing, `Rida.exe --releases FOLDER` reads `app.json`
from there.

## Style

C99 with `-pedantic -Wall -Wextra` and no warnings. No dependencies, ever. Each
file does one thing. Comments say why, not what. In the interface: no borders, no
divider lines, and every icon is an SVG path.

## AI Mode

It is part of the app and not an extension, because it holds a password and permissions,
which an extension must not be able to give, and is woven into the page. Off, it opens
nothing and starts no thread. There are two ways in:

- `ai/http.c`, at 127.0.0.1 and with a password, for any agent with a terminal;
- `Rida.exe --mcp`, another process that an AI program starts. `ai/mcp.c` speaks the
  Model Context Protocol by standard input and output, and asks the app through a named
  pipe (`ai/server.c`) that only the same user can open.

Both end in `serve()` (`ai/serve.c`), which checks the mode, waits when the tool is one
that waits, and refuses to give what was found out if the mode has been turned off
meanwhile. Each question is answered on the UI thread, where the state is: `ai/share.c`
and `ai/share_library.c` tell what there is, and `ai/share_part.c` does what an agent can
do. What takes long, such as the text of many pages (`ai/share_text.c`) or a picture
(`ai/picture.c`), is done on the thread that attends the question.

Conversations are in `ai/talk.c`, a file for each document in `companion/`, and are
drawn by `views/reader_talk.c` (on the page) and `views/reader_talks.c` (side panel).
`views/markdown.c` measures and draws what is said, and the pages of the add-ons. Its
formulas are made in `formula/`: the kit reads LaTeX (`kit/tex.h`), which never fails but tells what
it is not sure of (`TexDoubt`: a formula that is broken is shown as it was written), and
`layout.c` places every sign with the measures that Cambria Math brings for it, and what comes out is a list of
glyphs and bars, kept while it is on the screen.
The Markdown plugin reads formulas with the same code, and writes them as MathML.

`docs/ai-mode-reference.md` goes inside the program and is what the tool `guide` returns:
it has to change with the code, and so does `ai/mcp_tools.c`.
