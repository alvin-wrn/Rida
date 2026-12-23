# Themes and languages

Neither needs programming or compiling.

## A theme

Copy `plugins/themes/dark` to `plugins/themes/<id>`. Change `id`, `name`,
`author`, `description` and `preview` in `plugin.json`, and the colours in
`theme.json`. A colour you leave out comes from `base`, which is `dark` or
`light`.

| Colour | Where |
|---|---|
| `window`, `surface`, `raised` | the three levels of background, from back to front |
| `hover`, `active` | under the pointer; pressed, and the inside of fields |
| `text`, `muted` | main and secondary text |
| `accent`, `accent_hover`, `on_accent`, `accent_soft` | highlighted controls, the text on them, and a faint version for what is selected |
| `danger`, `on_danger` | warnings |
| `shadow`, `desk` | shadows; what is around the pages |
| `paper`, `paper_text`, `paper_link` | books that adapt to the window |
| `selection`, `found` | over text, so give them transparency: `#RRGGBBAA` |

There are no borders in Rīdā: `window`, `surface` and `raised` have to be told
apart by themselves.

## A language

Copy `plugins/languages/en` to `plugins/languages/<id>` and translate
`strings.json`. Leave the keys and the `{0}` `{1}` marks as they are; the order
of the marks may change. There is no language inside the app to fall
back on: a text that is missing shows as its key, in lower case. To check it:

```
build.bat tools
build\release\tools\strings.exe
```

## Trying it

```
build\release\tools\mkindex.exe local try
build\release\Rida.exe --data try\profile --catalog try
```

Then see [how to publish](publishing.md).
