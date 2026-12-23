# AI Mode: reading in company

With AI Mode on, an AI assistant can see what you are reading, so that you can talk
about it: *what does this paragraph mean*, *look at this part here*, *what was this
chapter about*. It does not control your computer and does not need you to copy
anything. [Español](ai-mode.es.md).

## Turn it on

1. *Settings > AI Mode > Share what I am reading*.
2. Connect your assistant, only once, with one of the two buttons below it.
3. Open a document and ask.

| Assistant | How |
|---|---|
| Claude Code | *Copy the command*, and paste it in a terminal |
| Claude Desktop | *Copy the configuration*, and add it to `claude_desktop_config.json` (*Settings > Developer > Edit config*). Then open the program again |
| Others | Any program that supports local MCP servers ("stdio"): the command is `Rida.exe`, and its argument `--mcp` |

If you move `Rida.exe` to another folder, connect it again. An assistant that only
runs on a web page or on the phone cannot reach your computer this way.

## What it sees

- The document, the page, the text on the screen and the table of contents, and any
  page of the open document.
- The text you select, with its paragraph.
- What the mouse points at, as text or as a picture. That is why it works with
  scanned books: put the mouse on it and say "this".
- The window of Rīdā, as you see it. Never other programs.
- Your library: titles, authors, file names, and how far you are in each one.

It can only look. It cannot turn pages, write, delete or open anything.

## Privacy

- It is **off** until you turn it on.
- Rīdā sends nothing to the internet for this. It answers programs of your own user,
  in this computer, and opens no network port.
- **What the assistant reads may go to the servers of its company**, under its terms.
  Think of it before opening a private document with the mode on.
- While it is on there is a mark at the top of the window. It glows when something
  is read, and pressing it takes you to the switch.
- Turning it off takes effect at once.

## If it does not work

| What happens | Why |
|---|---|
| "The app is closed, or its AI Mode is off" | Open Rīdā and look at the switch. If you open it with `--data`, the assistant needs the same `--data`: copy the command again |
| The assistant does not know what Rīdā is | It was not connected, or it was open while you did it: start it again |
| It talks about another page | It answers with what it saw before: tell it to look again |
| It does not understand a scanned page | It needs a model that can see pictures |

## For the agents, and for whoever programs one

[ai-mode-reference.md](ai-mode-reference.md): every tool, argument, field, limit
and error, with real examples. It is the same text the assistant gets with the tool
`guide`.
