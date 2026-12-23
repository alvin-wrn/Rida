# Formats

A format plugin is a DLL that exports `rida_format_entry`, which returns a table
of functions. It is described in
[`sdk/include/rida/format.h`](../sdk/include/rida/format.h).

- `open` must return quickly whatever the size of the file: read an index, not
  the content.
- `page_count` and `page_info` are called from the UI thread and must return at
  once. If a size is not known yet, give a guess and set `RIDA_PAGE_ESTIMATED`;
  the app calls `prepare_page` on a worker when it needs the truth.
- `render` draws a rectangle of a page. Several threads call it at the same time.
- `text` gives the words and where they are. Selecting, copying, searching,
  highlighting, counting and reading aloud all come from it, so it must also work
  on pages that were never prepared or shown.
- Formats whose text adapts to the window set `RIDA_FORMAT_REFLOW` and follow
  `RidaLayout`: colours, font, spacing.
- Files come from anywhere. A damaged one must give an error, never a crash.

You can use `kit/` (fonts, images, zip, XML, a 2D canvas) and what is in
`plugins/shared/`. The sources go in `plugins/formats/<id>/src`.

To try it without the app:

```
build.bat <id> tools
build\release\tools\probe.exe
```
