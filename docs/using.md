# Things worth knowing

## Which documents are listed

Settings > Library has two lists: folders to look in, which may be the whole
computer, and folders to leave out. Leaving out always wins, and covers
everything inside the folder. A document in a folder that is left out can still
be opened by hand.

With formats for Markdown or HTML installed, every such file in those folders is
listed, and programs bring many. If the whole computer is included, leave out the
folders of your projects, or turn the format off when you do not need it.

## Finding, grouping and deleting

- **Covers or a list.** The two buttons at the right change between both. In the list,
  press the name of a column to sort by it, and again to turn it round. The button at
  the end of the names, or the right button on them, chooses the columns: author,
  series, collections, tags, type, progress, time read, pages, size, opened and added.
  In a narrow window the last ones that fit are shown.
- **Filters.** Only a collection, or what is in none; only what is started, not started,
  finished or favourite; only a tag; only a type. They work together, each choice says
  how many documents it would leave, and they stay until you press the cross beside them.
- **Order.** Any section can be sorted. Numbers in a name count as numbers: volume 2
  goes before volume 10. *Continue reading*, *Most read* and others have
  an order of their own, which is the usual one there.
- **Titles.** They come from inside the files, but for those that are not real titles, such
  as *Untitled*, a date or the name of a draft: then you see the name of the file. Both
  things can be turned off in *Settings > Reading*, and a title that you write always wins.
- **Collections** are lists of your own, at the left. Add documents with the right
  button; one can be in several. Deleting a collection keeps its documents.
- **Several at once.** Press the round mark on a cover, or Ctrl+click; Shift+click
  takes everything in between, and dragging from an empty place draws a rectangle.
  The bar at the bottom works on all of them.
- **Deleting** does what you choose in Settings > Library:

| | |
|---|---|
| Trash of the app (the usual) | the document leaves the library, but its file is not touched until you empty the trash, or after the days you set |
| Recycle bin of Windows | the file goes there at once |
| For good | the file is deleted from the disk, after asking |

Bookmarks, highlights and notes are kept in every case, and come back if the same
file does. Notes and quotes have a trash of their own, in their pages, which is
emptied after 30 days unless you change it in Settings > Extensions.

## New versions of Rīdā

Rīdā looks for a newer one when it opens, and once a day. It is
downloaded, checked and put in the place of the present one without interrupting
you: it is used from the next time you open it, or at once with *Restart now*, which
comes back to the document you were reading. Your library, notes and add-ons stay.

Settings > About says which one you have, looks for another when you ask, and has two
switches: one to stop looking, and one to be told instead of having it installed.

If the folder of `Rida.exe` cannot be written, as some of Windows, you are told and
the page to download it opens. Keep it in a folder of yours for it to update by itself.

## Opening documents with Rīdā by default

Settings > Reading > *Default reader* lists each format you have installed and the
program that opens it now. Windows does not let a program choose itself, so *Choose in
Windows* adds Rīdā to its list and opens the page where you choose, format by format.
On versions of Windows without a page for each program, look for Rīdā in the general one.

Nothing is written in Windows until you press it, and then only for your user. If you move
`Rida.exe` or install other formats, the list is put right the next time it opens. *Remove
from the list of Windows* takes it all back.

## New versions of the add-ons

Rīdā reads the public list of add-ons when it opens, and once a day. What is new is
installed then, and a message says what. If you turn off *Install them by themselves*
in Settings > Extensions, you are only told: a number appears on **Add-ons**, with a
button to update each one or all of them. Looking for them can be turned off too.

## The font of the interface

Settings > Appearance changes the font of menus, lists and buttons. Documents keep
their own, or the one in *Reading style*. A font without letters is not accepted.

## Where add-ons are kept

You choose the folder the first time, and can change it in Settings > Extensions.
The usual one is `%APPDATA%\Rida\addons`. It is read with all its subfolders, six
levels deep: any folder with a `plugin.json` is an add-on, whatever its name.

- **Arrange it as you like.** Move the add-ons to subfolders of your own, with the
  app closed. Updates go beside the version they replace when its folder has the
  name of the add-on; otherwise to `<kind>s/<name>/<version>`.
- **Add one by hand** by leaving its folder there. *Read the folder again* finds it
  without restarting. If an add-on is there twice, the newest version counts.
- **Changing the folder copies** what you have to the new one. The old one is left
  as it is. If the new one has other things in it, a folder `Rida` is made inside.
- **What is deleted.** When you remove an add-on, only the files the app downloaded
  are deleted, at the next start. In the usual folder, one put by hand is deleted
  whole; in a folder of yours it stays, with its `plugin.json` renamed to
  `plugin.removed`.
- If the folder is on a drive that is not connected, the usual one is used until
  it is back.

## Add-ons that are off

Formats and extensions can be turned off and on without removing them. There is
always one language, one theme and one format: the last of each can neither be
removed nor, for a format, turned off. A document whose format is off offers to
turn it on.

## Searching the web

Select some text and press the globe. Nothing is sent anywhere until you do.
Settings > Web search says which engine is used; for one that is not in the list,
write its address with `%s` where the text goes.

**Your own searches** turn the text into a question. Each one has:

| | |
|---|---|
| Search for | the question. `$1` to `$9` are the groups of the expression, `$0` is the whole text and `$$` a dollar sign. Without an expression, `$1` is the text too |
| Only if it matches | a regular expression; the search is offered only for texts it matches. Capitals make no difference |
| Search engine | an address of its own, or the usual engine |
| Use it by itself | the globe uses it directly when it matches. If several do, the first one in the list wins |

When there is at least one, an arrow beside the globe shows those that suit the
selected text and what each would search for.

| Search for | Only if it matches | For |
|---|---|---|
| `what does $1 mean?` | `^(\w+)$` | a single word |
| `$1 $2 in metres` | `(\d+)\s*(miles\|feet)` | a distance |
| `who was $0?` | `^[A-Z]\w+ [A-Z]\w+$` | two words |

An expression can never hang the program: the time it takes grows with the length
of the text, whatever the expression. In exchange, there are no references to a
group inside the expression (`\1`) and no lookaround (`(?=`, `(?<=`).

## Reading with an AI agent

Settings > AI Mode, and *Copy the prompt* for the agent that you already use. It can
only look, or also answer you on the page. How to connect it, what it sees and what
it does not: [ai-mode.md](ai-mode.md).

## What draws the interface

Settings > Performance lists the graphics cards of the computer. **Automatic**
uses the one the screen is connected to when plugged in, so that frames are not
copied from one card to another, and the one that uses least power on battery or
when Windows is saving energy. It decides again when any of that changes. You can
also choose a card, or the processor only; the change is immediate.
