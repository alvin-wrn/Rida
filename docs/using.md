# Things worth knowing

## Which documents are listed

Settings > Library has two lists: folders to look in, which may be the whole
computer, and folders to leave out. Leaving out always wins, and covers
everything inside the folder. A document in a folder that is left out can still
be opened by hand.

With formats for Markdown or HTML installed, every such file in those folders is
listed, and programs bring many. If the whole computer is included, leave out the
folders of your projects, or turn the format off when you do not need it.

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

## What draws the interface

Settings > Performance lists the graphics cards of the computer. **Automatic**
uses the one the screen is connected to when plugged in, so that frames are not
copied from one card to another, and the one that uses least power on battery or
when Windows is saving energy. It decides again when any of that changes. You can
also choose a card, or the processor only; the change is immediate.
