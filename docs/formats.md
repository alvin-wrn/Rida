# Formats

A format plugin is a DLL that exports `rida_format_entry`, which returns a table of
functions. The app knows nothing about any kind of file: everything it opens comes
through that table, described in
[`sdk/include/rida/format.h`](../sdk/include/rida/format.h).

## A complete one

It opens PPM pictures as documents of one page:

```c
#include "rida/format.h"

#include <stdio.h>
#include <stdlib.h>

struct RidaDoc { int w, h; unsigned char *rgb; };

static void ppm_close(RidaDoc *d) {
    free(d->rgb);
    free(d);
}

static int ppm_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out) {
    (void)host, (void)password, (void)layout;
    FILE *f = _wfopen(path, L"rb");
    if (!f) return RIDA_ERR_IO;
    RidaDoc *d = calloc(1, sizeof(*d));
    int status = RIDA_ERR_FORMAT;
    if (!d) {
        status = RIDA_ERR_MEMORY;
    } else if (fscanf(f, "P6 %d %d 255", &d->w, &d->h) == 2 && fgetc(f) != EOF && d->w > 0 && d->h > 0 && d->w <= 20000 && d->h <= 20000) {
        size_t size = (size_t)d->w * (size_t)d->h * 3;
        d->rgb = malloc(size);
        status = !d->rgb ? RIDA_ERR_MEMORY : fread(d->rgb, 1, size, f) == size ? RIDA_OK : RIDA_ERR_FORMAT;
    }
    fclose(f);
    if (status == RIDA_OK) *out = d;
    else if (d) ppm_close(d);
    return status;
}

static int ppm_page_count(RidaDoc *d) { return (void)d, 1; }

static int ppm_page_info(RidaDoc *d, int page, RidaPageInfo *out) {
    (void)page;
    out->width = (float)d->w;
    out->height = (float)d->h;
    out->flags = 0;
    return RIDA_OK;
}

static int ppm_render(RidaDoc *d, int page, const RidaTile *t) {
    (void)page;
    for (int y = 0; y < t->h; y++) {
        if (t->cancel && *t->cancel) return RIDA_ERR_CANCELLED;
        for (int x = 0; x < t->w; x++) {
            int sx = (int)((float)(t->x + x) / t->scale), sy = (int)((float)(t->y + y) / t->scale);
            if (sx < 0 || sy < 0 || sx >= d->w || sy >= d->h) continue;
            const unsigned char *p = d->rgb + ((size_t)sy * (size_t)d->w + (size_t)sx) * 3;
            t->pixels[y * t->stride + x] = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
        }
    }
    return RIDA_OK;
}

const RidaFormat *rida_format_entry(uint32_t host_abi) {
    static const RidaFormat f = {
        .abi = RIDA_FORMAT_ABI, .struct_size = sizeof(RidaFormat), .id = "ppm", .version = "1.0.0",
        .open = ppm_open, .close = ppm_close, .page_count = ppm_page_count, .page_info = ppm_page_info, .render = ppm_render};
    return host_abi == RIDA_FORMAT_ABI ? &f : NULL;
}
```

It goes in `plugins/formats/ppm/src/ppm.c`, with this `plugins/formats/ppm/plugin.json`:

```json
{
  "id": "ppm",
  "type": "format",
  "api": 1,
  "version": "1.0.0",
  "name": "PPM",
  "author": "You",
  "description": "Opens PPM pictures.",
  "entry": "ppm.dll",
  "extensions": ["ppm"]
}
```

## Trying it without the app

```
build.bat ppm tools
build\release\tools\probe.exe build\release\plugins\ppm\ppm.dll picture.ppm -o page
```

`probe` writes `page-1.png`. With `--text`, `--outline` and `--links` it shows what those
give, and with `--threads 8` it draws the same pages several times at once and checks
that they are equal.

## Functions

| | |
|---|---|
| `open(host, path, password, layout, out)` | must return quickly whatever the size of the file: read an index, not the content |
| `close(doc)` | |
| `page_count(doc)` | on the UI thread: at once |
| `page_info(doc, page, out)` | the same. If the size is not known yet, give a guess and `RIDA_PAGE_ESTIMATED` |
| `render(doc, page, tile)` | draws a rectangle of the page |

These may be `NULL`:

| | |
|---|---|
| `prepare_page(doc, page)` | the slow work of a page, on another thread; afterwards `page_info` is exact |
| `text(doc, page, fn, user)` | the words and where they are, in reading order |
| `outline(doc, fn, user)` | the contents |
| `links(doc, page, fn, user)` | to a page, or with `page` -1 to an address |
| `metadata(doc, key, buf, size)` | `"title"`, `"author"`, `"series"`, `"publisher"`, `"date"`, `"language"`, `"subject"`, `"description"`; returns the length, 0 if the file does not say |
| `set_layout(doc, layout)` | for formats whose text adapts |

- **From `text` comes everything that is done with words**: selecting, copying,
  searching, highlighting, counting, reading aloud, and the places of notes and
  drawings. It has to work on pages that were never prepared or shown.
- `text`, `outline` and `links` call `fn` once for each thing. If it returns 0, stop.
- A file that needs a password gives `RIDA_ERR_PASSWORD`; the app asks for it and
  opens it again.

## Units

Pages are measured in CSS pixels, 1/96 inch, with y going down. In a `RidaTile`,
`x`, `y`, `w` and `h` are pixels of the page already multiplied by `scale`. Its pixels
are `0xAARRGGBB`, premultiplied, and come filled with the colour of the paper.
`stride` is in pixels. When `cancel` is no longer 0 nobody wants the tile: stop.

## Threads

Several threads use the same document at once, in any function except `set_layout`
and `close`, which always run alone. Protect whatever you keep between calls.

## Text that adapts

Formats like EPUB set `RIDA_FORMAT_REFLOW` in `flags`. Each "page" is then a section
as long as it needs, and `RidaLayout` says how it has to be: `width`, `height` of the
reading area, `font_scale`, colours, and what the reader prefers over the publisher:
`font_family`, `line_height`, `margin`, `align`, `letter_spacing`, `word_spacing`. Zero or
`NULL` means no preference. Its strings are only good during the call.

## Rules

- Files come from anywhere. A damaged one must give an error, never a crash, nor take
  forever, nor all the memory.
- Never write to the document.
- You can use `kit/` (fonts, images, zip, XML, a 2D canvas) and what is in
  `plugins/shared/`. Nothing from outside.
