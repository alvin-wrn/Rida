<p align="center"><img src="assets/logo.svg" width="110" alt=""></p>

<h1 align="center">Rīdā</h1>

<p align="center"><b>Read alone, or bring your own AI agent.</b><br>
Ask about any passage, equation or illustration without leaving the page.</p>

<p align="center">A light document reader for Windows, written from scratch in C99.<br>
EPUB, PDF, DjVu, Word, Markdown and HTML. No libraries, no frameworks, no runtime.</p>

<p align="center"><a href="#download">Download</a> · <a href="docs/tour.md">Tour</a> · <a href="docs/using.md">Using it</a> · <a href="#building">Building</a> · <a href="#making-add-ons">Making add-ons</a> · <a href="README.es.md">Español</a></p>

![A question about an equation, answered on the page by one model; the next one is answered by another, which goes on from there](docs/images/agents.gif)

<p align="center"><sub>One conversation, two models: the second goes on from what the first one said. Their answers are real; the waits are shortened.<br>
It works with the agent you already use, such as Claude Code, Codex or Antigravity, and it is off until you turn it on. <a href="docs/ai-mode.md">How it works</a></sub></p>

## Download

**[Download Rīdā](https://github.com/alvin-wrn/Rida/releases/latest/download/Rida.exe)**: one
file of 1.9 MB for 64-bit Windows, with nothing to install. From then on it
[updates itself](docs/using.md#new-versions-of-rīdā), or only tells you, as you prefer. All
versions are in [Releases](https://github.com/alvin-wrn/Rida/releases).

Windows may say that it "protected your PC", because the program is not signed.
*More info > Run anyway* opens it. GitHub builds it from the source you see here;
you can also [build it yourself](#building).

## What it does

![Library](docs/images/library.png)

- **Opens** EPUB 2 and 3, PDF, DjVu, Word (docx), Markdown (with LaTeX formulas) and HTML. Each format is
  an add-on; you download only the ones you use.
- **Fast.** Files are opened by reading their index, not their content. Pages are
  drawn in tiles on worker threads, and only what is on the screen is drawn. It
  uses the graphics card that suits best, the one you choose, or the processor.
- **Finds your documents** in the folders you choose or in the whole computer,
  without those you leave out.
- **In order.** Covers or a list with the columns you choose, collections of your own,
  filters by collection, status, tag and type, several documents at once,
  and a trash in case you change your mind.
- **Yours.** Page colours, contrast, brightness and warmth; any font, including
  ones you add; one or two pages, scrolling or page by page. Books whose text flows can
  scroll without a break or as separate pages.
- **In company.** With [AI Mode](docs/ai-mode.md), which is off until you turn it on, your AI
  agent sees the page, the text you select and what you point at, scanned pages
  included. Let it only look, or also take part: ask about a passage or a part of the
  page, and it answers beside it, with formulas, tables and code if needed, highlights
  and leaves notes.
- **Your default reader, if you want.** Settings shows what opens each format and leads to
  [the page of Windows](docs/using.md#opening-documents-with-rīdā-by-default) where you choose.
- **Remembers.** Position, bookmarks, highlights, notes, reading time. All of it
  stays on your computer, and highlights follow their text when the file changes.
- **Extensible.** Themes, languages, formats and extensions are found, installed,
  updated and turned off from inside the app, and kept in the folder you choose.

| | |
|---|---|
| ![Contents](docs/images/reader-contents.png) | ![Reading style](docs/images/reader-style.png) |
| Contents that fold, bookmarks, highlights | Colours, light, layout and text |
| ![Drawing](docs/images/reader-draw.png) | ![Quotes](docs/images/quotes.png) |
| Draw on any page | Lists of quotes from every document |
| ![Web searches](docs/images/reader-web.png) | ![Folders](docs/images/browser.png) |
| Web searches of your own | A folder browser that shows what is inside |
| ![AI Mode](docs/images/reader-ai.png) | ![Statistics](docs/images/statistics.png) |
| Ask your AI agent about a passage, on the page | What you read and when, only for you |

Every view, one by one: [a tour of Rīdā](docs/tour.md).

## Good to know about AI Mode

- **In the ChatGPT app, use Codex and not a ChatGPT chat.** The chat runs its commands isolated,
  without network, not even to your own computer: it is a limit of that program and not of the
  connection. Codex can connect, depending on its permissions, and so can both by MCP:
  [how to do it](docs/ai-mode.md#chatgpt-and-codex). Other agents that use a
  terminal, such as Antigravity or Claude Code, connect with the prompt alone.
- **How long an answer takes depends on your agent.** Your question reaches it at once, since
  everything happens inside your computer. If it takes a while, it is thinking, or reading more
  of the book to answer you better.
- **Several boxes, one conversation.** Behind them all there is the same agent in the same
  session. Ask in a new one about "what we said before" and it will usually know; that depends
  on the agent. You can also go on with a different agent: it gets what was said before in that box.
- **Say goodbye before you close it:** "Thank you for everything! That is all for today. Stop listening,
  and close the server and whatever you have opened". So it ends well what it started. The server
  of Rīdā closes by itself, with Rīdā.

All about it: [AI Mode](docs/ai-mode.md).

## Why no dependencies

A book in EPUB is a web page in a box, and the usual answer is to ship a whole
browser with the reader. Rīdā has its own engine instead, with what documents use
and nothing else: no scripts, no network, no animations. The same goes for PDF,
fonts, images and the interface. The program takes about 1.9 MB, and everything it
does can be read in this repository.

What of CSS works, what does not and why: [docs/css-support.md](docs/css-support.md).

## Keys

| Key | Does |
|---|---|
| Ctrl+O, Ctrl+L, Ctrl+, | open a file, library, settings |
| Ctrl+F, F3, Shift+F3 | find, next, previous |
| Ctrl+A, Ctrl+C | select everything, copy |
| Ctrl+D | bookmark this place |
| Ctrl+B, Ctrl+T | side panel, reading style |
| Ctrl+G | go to a page |
| Alt+Left, Alt+Right | back to where you were before following a link, forward again; also the side buttons of the mouse |
| Wheel, pressed | scroll by moving the mouse away from there |
| Ctrl+wheel, Ctrl+0 | zoom or text size, back to normal |
| Space, Page Down, arrows | move |
| F11 | full screen |
| In the library: arrows, Enter | choose a document, open it |
| Ctrl+click, Shift+click, Ctrl+A | choose several, a range, all |
| F2, Delete | rename, delete |

Extensions add theirs: Ctrl+M saves a note, Ctrl+Q a quote, Ctrl+Shift+D draws.

## Privacy

There is no account and nothing is measured or sent. Rīdā uses the network to read
the catalog of add-ons and whether there is a newer Rīdā (when it opens and once a day;
each can be turned off), to show the pages of the add-ons, and to download those you
install and the new versions. A web search opens in your
browser, only when you press it. If you turn on [AI Mode](docs/ai-mode.md#privacy), programs of
yours in this computer can see what you read, and what they do with it is up to them.

## How it is made

The development of Rīdā is directed by a human programmer with real experience in both web
development and native development in C, who decides what is built, how it should work and
what is good enough. The writing of the code is delegated to artificial intelligence agents.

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
window. How the program is organised: [docs/architecture.md](docs/architecture.md).

## Making add-ons

| | |
|---|---|
| [Themes and languages](docs/themes-and-languages.md) | a JSON file, no programming |
| [Extensions](docs/extensions.md) | a DLL that reacts to events and adds commands, views, drawings and settings |
| [Extension API reference](docs/api-extensions.md) | every event, function and control |
| [Formats](docs/formats.md) | a DLL that teaches Rīdā to open something new, with its reference |
| [How to publish](docs/publishing.md) | a pull request; the rest is automatic |

## Licence

[MIT](LICENSE)

## Support

Rīdā is free, and nothing in it is kept for those who pay. If you find it useful
and would like to support its development, you can do so on Patreon. Always
appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-C37B52?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)

## Other projects

When I consider a project ready to use, I share it on Twitter, in case you are interested.

[![Follow @alvin_wrn on X](https://img.shields.io/badge/Follow-%40alvin__wrn-C37B52?style=for-the-badge&logo=x&logoColor=white)](https://x.com/alvin_wrn)
