# AI Mode: reading in company

With AI Mode on, the AI agent that you already use reads along with you: *what does
this paragraph mean*, *look at this figure*, *what was this chapter about*. You do not
have to copy anything, and it does not control your computer.
[Español](ai-mode.es.md).

There are two modes, and it is off until you choose one:

| Mode | What your agent does | Where you talk |
|---|---|---|
| **Look only** | It sees what you read | In its own window |
| **Take part** | It also highlights, leaves notes, reads aloud and answers you | On the page, beside the text |

## Turn it on

1. *Settings > AI Mode*, and choose *Look only* or *Take part*.
2. Press *Copy the prompt* and paste it in the chat of your agent. It carries the
   address, the password and all that the agent needs to begin.
3. Open a document and ask.

It works with any agent that can use a terminal, or make HTTP requests, **in this
computer**: Claude Code, Codex, Gemini CLI, an agent inside your editor... One that
only lives on a web page or on the phone cannot reach your computer.

The prompt is good for the next days too, until you press *New password*. Each time
that you want company, paste it again in a new conversation.

### The other way: MCP

If your program supports local MCP servers, connect it once and you will not need
the prompt or the password. It is at the end of the same page of settings:

| Program | How |
|---|---|
| Claude Code | *Copy the command*, and paste it in a terminal |
| Claude Desktop | *Copy the configuration*, and add it to `claude_desktop_config.json` (*Settings > Developer > Edit config*). Then open the program again |
| ChatGPT (the app for Windows) and Codex | *Copy for ChatGPT and Codex*, and add it at the end of `config.toml`, in the folder `.codex` of your user. Then open the program again |
| Others | A local server ("stdio"): the command is `Rida.exe`, and its argument `--mcp` |

With the ChatGPT app, read first [ChatGPT and Codex](#chatgpt-and-codex).

If you move `Rida.exe` to another folder, connect it again. To talk on the page,
ask it to stay listening: "keep me company in Rīdā and stay listening".

## Look only

You talk in the window of your agent, and it looks at your screen when you ask.
"This" is, in this order:

1. **the part you have framed**: hold <kbd>Alt</kbd> and drag over the page, or use
   the button of the lower bar. For figures, formulas and scanned books. It stays
   until you press its cross;
2. **the text you have selected**;
3. **what the mouse was on**, even if you have gone to the other window to write.

You can also ask it to follow you while you read.

## Take part

### Ask on the page

- **About a text:** select it and press the star, or <kbd>Ctrl</kbd>+<kbd>E</kbd>.
- **About a part of the page:** hold <kbd>Alt</kbd> and drag, or use the button of
  the lower bar.
- **About the whole page:** *Ask*, in the conversations of the side panel, or with a
  right click.

A box opens beside it. Write, or choose one of the usual questions. <kbd>Enter</kbd>
sends, and <kbd>Shift</kbd>+<kbd>Enter</kbd> makes a new line. The box tells what your
agent is doing:

| You see | It means |
|---|---|
| A lit dot, *Listening* | It gets what you write at once |
| A lit dot, *Thinking*, and three dots that bounce where the answer will be | It has your question and is preparing the answer |
| A lit dot, *Working on it* | It is looking at something in Rīdā, without a question of yours |
| A grey dot, *Following you* | It sees where you go, but does not get questions |
| A grey dot, *Not listening* | Your question waits until it comes back. If it has stopped, tell it in its chat to go on listening |

The box opens in the margin of the page or, if there is no room, next to what you ask
about, without covering it. **Drag it by its top** to put it elsewhere; a double click there
puts it back. With the box closed, the dots bounce in the bubble on the page and in the list
of the side panel, and the mark at the top of the window has a lit dot while an agent is
connected. If a question is not answered in five
minutes, the dots stop and the box says so.

### How long an answer takes

It depends on your agent, not on the connection. Your question gets to it at once, because
everything happens inside this computer. From there, it decides how to work: it may
answer with what it has in front of it, or read several chapters first to answer you
better, and that can take from seconds to minutes. A faster model, or one with less
reasoning effort, answers sooner. If you are in a hurry, tell it: "answer me briefly, without
looking at the rest of the book".

### Several boxes, one conversation

Each box is about a place, but behind them all there is the same agent, in the same session.
So you can ask about a formula, open another box two pages later and say "how does it
relate to what we said before?": it usually knows, although the box looks new. It
depends on the agent, on how much it remembers in one session, not on Rīdā.

**You can go on with another agent** in a box that you began with a different one. Each
message keeps the name of who wrote it, and the box takes the name of the last. With your
question, the new agent gets the last 12 messages of that box, whoever wrote them, and it can
read the ones before and the other boxes of the document. It does not get what you talked
about outside Rīdā, in the window of the other agent. If you want it to look further back, say
so: "read all that we have said in this document".

### When you finish

Say goodbye before closing anything: "Thank you for everything! That is all for today. Stop
listening, and close the server and whatever you have opened". So your agent can end well
what it started: the command with which it listens and, if it made one, a server of its own.
If you just close its program, some of it may be left running.

The server of Rīdā is another thing, and you do not have to take care of it: it closes with
Rīdā, or when you turn AI Mode off, and those who were listening are told.

### What it leaves

- **Marks** in its own colours. The bubble opens the conversation, and a dot says that
  there is something you have not read.
- **Answers with their format**: lists, tables, code and formulas, such as a derivation step
  by step. A formula that is too wide can be moved sideways, and copying gives its LaTeX.
  One that is not understood, or not complete, has a small warning beside it, and your agent
  is told, so that it can correct it. You can write formulas too, between `$`. Images are not loaded, and a link shows its
  address before you press it.
- **Answers to choose from**, when it offers them, with a click.
- **Passages** under an answer: press one to go there. The arrow of the lower bar
  brings you back.
- **Everything together**, in the side panel, tab *Conversations with your agent*.
  From there you can copy it all, or remove at once what agents have marked.

If you like one of its marks, the marker in its box keeps it as a highlight of your
own. What you remove can be undone for a moment.

### What you let it do

| Permission | If you turn it off |
|---|---|
| Speak first | It is asked to wait for your questions |
| Take you to a place | It tells you where it is, and does not move your page |
| Read aloud | It only writes |
| Your notes | It does not see what you have highlighted and written |
| Your library | It does not see what other documents you have |

The first one is a request to the agent; Rīdā enforces the other four. Your
highlights can still be seen in a picture of the page.

## Where the conversations are

In this computer, in the folder `companion` of the profile of Rīdā, one file for each
document, apart from your notes. They are there when you open the document again,
also with AI Mode off, and they go after the document if you rename it in Rīdā.
Removing them in the side panel removes them from the disk.

## Privacy

- It is **off** until you turn it on.
- Rīdā sends nothing to the internet for this. It only answers programs in this
  computer, and only with the password. It cannot be reached from other computers,
  nor from a web page open in your browser.
- **What the agent reads may go to the servers of its company**, under its terms.
  Think of it before opening a private document with the mode on.
- The password lets any program of this computer in. Do not paste the prompt where
  others can read it. *New password* throws out whoever has the old one.
- It never can: change your documents or your own notes, open or delete anything, or
  see other programs.
- While it is on there is a mark at the top of the window. It glows when something is
  read, and pressing it takes you to the settings.
- Turning it off takes effect at once, also for what was half done.

## ChatGPT and Codex

**In short: in the ChatGPT app, use Codex and not a ChatGPT chat.** It takes the same prompt,
and answers on the page like any other agent. What decides is the permission it has.

A ChatGPT chat runs its commands
[isolated](https://learn.chatgpt.com/docs/agent-approvals-security), without network, and
not even this computer can be reached from there. That is why ChatGPT says that it cannot
connect while Rīdā says that nobody has asked: both are right. It is a limit of that
program. Others, such as Antigravity or Claude Code, connect with the prompt alone.

Codex does the same if its permissions are the restricted ones. What you can do:

1. **Use Codex with the prompt.** It has been seen to work with its permissions in *Full
   access*, which takes the isolation away. Mind that this is for everything it does in your
   computer and not only for Rīdā: choose it only if you already work like that.
2. **Connect it by MCP**, with *Copy for ChatGPT and Codex*, as told [above](#the-other-way-mcp).
   It is done once, and it does not need the network that they lack.
3. **Let it ask you.** In the [permissions](https://learn.chatgpt.com/codex/permission-modes)
   below the box where you write to it, choose *Ask for approval*, and tell it: "make the request
   outside the sandbox". With *Approve for me*, a reviewer of its own decides, and it may refuse
   without asking you.
4. **Use another agent** for reading.

## If it does not work

| What happens | Why |
|---|---|
| The agent says that it cannot connect | Rīdā is closed, or the mode is off. If it runs inside a container, a virtual machine or the cloud, `127.0.0.1` is another computer: use one that runs in this Windows |
| The same, with Rīdā open, the mode on and *No agent has asked yet* | Its terminal has no network. See [ChatGPT and Codex](#chatgpt-and-codex) |
| It takes long to answer | It is working, not waiting for the network: see [how long an answer takes](#how-long-an-answer-takes) |
| "wrong_password" | You renewed it: copy the prompt again |
| It answers in its chat and not on the page | Tell it: "answer in Rīdā, with reply" |
| *Not listening* | It ended its turn. Tell it: "go on listening" |
| "The app is closed, or its AI Mode is off", by MCP | The same as the first one. If you open Rīdā with `--data`, the agent needs the same `--data`: copy the command again |
| It talks about another page | It answers with what it saw before: tell it to look again |
| It does not understand a scanned page | It needs a model that can see pictures |

## For the agents, and for whoever programs one

[ai-mode-reference.md](ai-mode-reference.md): every tool, argument, field, limit
and error, by HTTP and by MCP, with real examples. It is the same text that the
agent gets from Rīdā.
