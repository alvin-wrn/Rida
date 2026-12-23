# Markdown

Opens Markdown files as pages for reading.

- CommonMark, and what GitHub adds: tables, tasks, ~~strikethrough~~, footnotes,
  alerts and bare addresses
- Contents from the headings, and links to them
- Links to other documents beside it open here too
- Title and author from the front matter
- Mathematics in LaTeX: `$x^2$` in a line, `$$...$$` or a `math` block apart; also
  `\(...\)`, `\[...\]` and `\begin{align}`

Only the mathematics of LaTeX: there are no packages nor `\newcommand`, and a command that
is not known is shown by its name. Diagrams are shown as they were written.

A link to a part of another document (`other.md#part`) opens that document at its
beginning, for now.
