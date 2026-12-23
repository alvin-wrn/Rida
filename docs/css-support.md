# HTML and CSS support

What the engine in `plugins/shared/web` does with the documents it is given.
EPUB chapters use it directly; Word documents are translated to the same boxes.

- **Yes**: works for what books use, known differences are noted.
- **Part**: read and applied, with the limits given.
- **No**: ignored, as CSS asks for unknown things. Nothing breaks, it is not seen.

"Tested" means there is a check in `tests/web_test.c`. The rest was looked at in
real books or in pages written for the purpose; nothing has been compared
with a browser pixel by pixel, nor run against the W3C test suites.

## Documents

| | State | Notes |
|---|---|---|
| HTML | Part | Tolerant parser: implied and unclosed tags, tables, entities. Formatting tags closed by a block are not reopened inside it (`<p><b>x<div>y` leaves y without bold). Tested |
| XHTML | Yes | Namespaces, CDATA, entities of the document's own DOCTYPE are skipped. Tested |
| Encodings | Yes | UTF-8, UTF-16 and those Windows knows, by BOM or declaration |
| Nesting | Yes | Limited: what is deeper than the limit is laid out as siblings. Tested |
| Scripts | No | Never run. `<noscript>` is hidden |
| Forms | Part | Drawn, they do nothing |
| Audio, video | Part | A placeholder with the poster; not played |
| MathML | Part | Fractions with their bar, simple super and subscripts. No roots, matrices, or stretched brackets |
| Ruby | Yes | One level of annotation; a second one (`rtc`) is hidden. Tested |

## Selectors and cascade

| | State | Notes |
|---|---|---|
| Selectors level 3 | Yes | Tested |
| `:is` `:where` `:not` with lists, `:lang`, `:dir`, `:nth-child(… of …)` | Yes | |
| `:has`, nesting of rules | No | |
| `::before` `::after` `::marker` `::first-letter` `::first-line` | Yes | |
| `:hover`, `:focus`, `:active` | No | Never match |
| Specificity, `!important`, `inherit`, `initial`, `unset` | Yes | `revert` acts as `unset`. Tested |
| Custom properties, `var()` | Yes | Tested |
| `calc()` `min()` `max()` `clamp()` | Yes | Tested. No trigonometry, `round()` and the like |
| `@import`, `@media`, `@supports` | Yes | Tested. Print rules do not apply |
| `@font-face` | Yes | `unicode-range`, several sources, `local()`. TrueType, OpenType, WOFF and WOFF 2, recognised by their content; `format()` is not looked at. Tested |
| `@layer`, `@scope` | Part | The rules inside apply, without the special order |
| `@container`, `@page`, `@counter-style`, `@keyframes` | No | |

## Values

| | State | Notes |
|---|---|---|
| Lengths | Yes | Absolute, relative to font, root and window |
| Colours | Yes | Names, hex, `rgb` `hsl` `hwb` `lab` `lch` `oklab` `oklch`, `currentColor`. `color()` is read as sRGB whatever its space. Not `color-mix()` or `light-dark()` |

## Boxes

| | State | Notes |
|---|---|---|
| Block and inline formatting, collapsing margins | Yes | Tested |
| Sizes, `min-`/`max-`, `box-sizing`, `aspect-ratio` | Yes | Tested |
| Floats and `clear` | Yes | Tested. No `shape-outside` |
| `position` | Part | Relative and absolute, tested. `fixed` acts as `absolute`, `sticky` as `relative` |
| `z-index`, stacking contexts | Yes | Tested. An inline box with `z-index` is painted with its line |
| `overflow` | Part | Clips; there is no scrolling inside a page |
| Flexbox | Yes | Tested. Items are not split between pages |
| Grid | Part | Explicit and automatic tracks, `fr`, `minmax`, `repeat`, areas, named lines, spans, automatic placement. Tested. No `subgrid` or baseline alignment |
| Tables | Yes | Automatic and fixed layout, spans, both border models, captions, headers repeated on each page. Tested |
| Columns | Part | Balanced columns with rules. No `column-span` or `column-fill`; more than two levels of columns become one; in paged documents, columns longer than a page become one |
| Lists, counters, generated content | Yes | Tested. Numbering in Latin, Greek, Roman, Armenian, Georgian, Hebrew, Japanese and Chinese, among others |
| Page breaks | Yes | `break-*`, `orphans`, `widows`; only in paged documents (Word). Tested. EPUB chapters are one continuous page |

## Text

| | State | Notes |
|---|---|---|
| Alignment, justification, indents, spacing, `white-space`, `text-transform` | Yes | Tested. Justification is line by line, not for the whole paragraph |
| Hyphenation | Part | Soft hyphens, tested. `hyphens: auto` has no dictionaries |
| Japanese and Chinese line breaking | Yes | Closing punctuation and small kana never start a line. No hanging punctuation nor compressed spacing |
| Vertical writing | Part | `vertical-rl` for whole documents: upright kana and kanji, vertical forms, ruby, `text-combine-upright`, upright pictures. Tested in part. `vertical-lr` is taken as `vertical-rl`; a vertical block inside a horizontal page is horizontal |
| Right to left | Part | Hebrew and Arabic in order, with joined Arabic letters. `unicode-bidi` is ignored. Tested in part |
| Other complex scripts (Devanagari, Thai, Khmer…) | No | Letters appear, not reordered or combined; Thai does not break between words |
| Decorations, shadows, emphasis marks, small capitals | Yes | Blurred shadows are approximate |
| Kerning, standard ligatures | Yes | No other OpenType features (`font-feature-settings`, old-style figures…) |
| Fallback between fonts | Yes | Character by character |

## Painting

| | State | Notes |
|---|---|---|
| Borders in all styles, rounded corners, shadows, outlines | Yes | No `border-image` |
| Backgrounds | Yes | Several, positioned, sized and repeated. Tested. With `background-clip: text` the letters take one colour |
| Gradients | Yes | Linear, radial, conic, repeating |
| `opacity`, `mix-blend-mode` | Yes | On inline boxes, only the opacity of the text |
| 2D transforms | Yes | Tested. No 3D |
| Pictures | Yes | PNG, JPEG, GIF, BMP, SVG and WebP, by content. Animations show their first frame. Tested in part |
| `object-fit`, `object-position` | Part | Not in vertical writing |
| `filter`, `clip-path` and `mask` on HTML, animations | No | |

## SVG

| | State | Notes |
|---|---|---|
| Shapes, paths, groups, transforms, `viewBox`, `use`, `symbol`, nested `svg` | Yes | Tested in part. Inside `use`, a colour equal to that of the place where the element was written is taken as inherited |
| Fills, strokes, dashes, gradients | Yes | Radial gradients ignore the focal point |
| `clipPath`, `image` | Yes | |
| Text | Part | One line, `tspan`, anchors. No text along a path |
| Patterns, masks, filters, markers, `foreignObject` | No | A pattern uses the fallback colour, if there is one |

## Where the reader has a say

- **Pictures** taller than the page are reduced, both sides alike, so that they
  can be seen whole. Those that filled the line are centred.
- **Dark theme**: text and background colours set by the author have their
  lightness turned around, keeping the hue. Pictures do not change; those with
  a transparent ground get light paper behind.
- **Font, line height, alignment and spacing** chosen by the reader win over the
  author's in running text. Code, symbols and mathematics keep their fonts;
  headings, centred and right-aligned text keep their alignment.

## Adding a property

Add a field to `Style` (`css/style.h`; before `inherited_end` if children
inherit it) and a line to the registry in `css/props.c`: name, field, parser and
initial value. The cascade, `var()`, `inherit` and the rest work from there.