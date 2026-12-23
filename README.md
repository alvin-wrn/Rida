<p align="center"><img src="assets/logo.svg" width="110" alt=""></p>

# Rīdā

A document reader for Windows, written from scratch in C99. No libraries, no
frameworks, no runtime: only a C compiler and what Windows already has.

[Leer en español](README.es.md)

- **Opens** EPUB 2 and 3, PDF, DjVu and Word (docx). Each format is an add-on;
  you download only the ones you use.
- **Fast.** Files are opened by reading their index, not their content. Pages are
  drawn in tiles on worker threads, and only what is on the screen is drawn. It
  uses the graphics card that suits best, the one you choose, or the processor.
- **Yours.** Page colours, contrast, brightness and warmth; any font, including
  ones you add; one or two pages, scrolling or page by page.
- **Remembers.** Position, bookmarks, highlights, notes, reading time. All of it
  stays on your computer.
- **Extensible.** Themes, languages, formats and extensions are found, installed,
  updated and turned off from inside the app.

[Things worth knowing](docs/using.md): folders, web searches of your own, graphics cards.

## Keys

| Key | Does |
|---|---|
| Ctrl+O, Ctrl+L, Ctrl+, | open a file, library, settings |
| Ctrl+F, F3, Shift+F3 | find, next, previous |
| Ctrl+A, Ctrl+C | select everything, copy |
| Ctrl+D | bookmark this place |
| Ctrl+B, Ctrl+T | side panel, reading style |
| Ctrl+G | go to a page |
| Alt+Left | back to where you were before following a link |
| Ctrl+wheel, Ctrl+0 | zoom or text size, back to normal |
| Space, Page Down, arrows | move |
| F11 | full screen |

## Building

You need [WinLibs](https://winlibs.com) or any other MinGW-w64 GCC in the PATH.

```
build.bat
build\release\Rida.exe
```

The app takes its add-ons from this repository. To use the ones you have just
built when it cannot be reached, put them beside the program:

```
build\release\tools\mkindex.exe local build\release\catalog
```

`build.bat debug app`, `build.bat pdf`, `build.bat tests` build only that. The
programs in `build\release\tests` check everything that can be checked without a
window.

## Making add-ons

- [Themes and languages](docs/themes-and-languages.md): a JSON file, no programming
- [Extensions](docs/extensions.md): a DLL that reacts to events and adds commands, tabs and settings
- [Formats](docs/formats.md): a DLL that teaches Rīdā to open something new
- [How to publish](docs/publishing.md): a pull request; the rest is automatic

How the program is organised: [docs/architecture.md](docs/architecture.md). What
of CSS works: [docs/css-support.md](docs/css-support.md).

## Licence

[MIT](LICENSE)

## Support

Rīdā is free, and nothing in it is kept for those who pay. If you find it useful
and would like to support its development, you can do so on Patreon. Always
appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-C37B52?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)
