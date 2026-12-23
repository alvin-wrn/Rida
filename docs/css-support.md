# HTML and CSS support

What the engine in `plugins/shared/web` does with the documents it is given.
EPUB chapters use it directly; Word documents are translated to the same boxes.

It is the engine of a document reader, not of a browser: it has what books and
documents use. What is missing is either of no use on a page, and is listed with
its reason under [Deliberate limits](#deliberate-limits), or not done yet, and is
under [Still open](#still-open).

- **Yes**: works for what books use, known differences are noted.
- **Part**: read and applied, with the limits given.
- **No**: ignored, as CSS asks for unknown things. Nothing breaks, it is not seen.

"Tested" means there is a check in `tests/web_test.c` or the files it includes
(`web_effects.h`, `web_math.h`). "Compared" means that pages written for the
purpose were put side by side with Microsoft Edge and looked at: the result is
practically the same, not equal pixel by pixel. Nothing has been run against the
W3C test suites.

## Documents

| | State | Notes |
|---|---|---|
| HTML | Yes | Tolerant parser: implied and unclosed tags, tables, entities, formatting tags that outlive the paragraph they were opened in. Tested |
| XHTML | Yes | Namespaces, CDATA, entities of the document's own DOCTYPE are skipped. Tested |
| Encodings | Yes | UTF-8, UTF-16 and those Windows knows, by BOM or declaration |
| Nesting | Yes | Limited: what is deeper than the limit is laid out as siblings. Tested |
| Scripts | No | Never run, see below. `<noscript>` is hidden |
| Forms | Part | Drawn, they do nothing |
| Audio, video | Part | A placeholder with the poster; not played |
| MathML | Yes | See [Mathematics](#mathematics) |
| Ruby | Yes | Two levels of annotation, over and under (`rtc`). Tested |

## Selectors and cascade

| | State | Notes |
|---|---|---|
| Selectors level 3 | Yes | Tested |
| `:is` `:where` `:not` with lists, `:lang`, `:dir`, `:nth-child(… of …)` | Yes | |
| `:has`, nesting of rules | Yes | Tested. `:has` looks at a limited number of elements per document, so that a hostile one cannot stop the reader |
| `::before` `::after` `::marker` `::first-letter` `::first-line` | Yes | |
| `:hover` `:focus` `:active` `:target` `:visited` | No | Never match, see below |
| Specificity, `!important`, `inherit`, `initial`, `unset` | Yes | `revert` acts as `unset`. Tested |
| `@layer` | Yes | Named, nested and anonymous, `@import … layer()`. Tested |
| Custom properties, `var()` | Yes | Tested |
| `calc()` `min()` `max()` `clamp()`, trigonometry, `pow()` `sqrt()` `round()` `mod()`… | Yes | Tested |
| `@import`, `@media`, `@supports` | Yes | Tested. Print rules do not apply |
| `@font-face` | Yes | `unicode-range`, several sources, `local()`. TrueType, OpenType, WOFF and WOFF 2, recognised by their content; `format()` is not looked at. Tested |
| `@counter-style`, `symbols()` | Yes | All systems, `extends`, ranges, padding, fallback. Tested |
| `@container`, `@scope`, `@page`, `@keyframes` | No | Their rules do not apply, see below |

## Values

| | State | Notes |
|---|---|---|
| Lengths | Yes | Absolute, relative to font, root and window. Not those of containers (`cqw`…) |
| Colours | Yes | Names, hex, `rgb` `hsl` `hwb` `lab` `lch` `oklab` `oklch`, `color()` in its spaces, `color-mix()`, `light-dark()`, `currentColor`. All end in sRGB. Tested |

## Boxes

| | State | Notes |
|---|---|---|
| Block and inline formatting, collapsing margins | Yes | Tested |
| Sizes, `min-`/`max-`, `box-sizing`, `aspect-ratio` | Yes | Tested |
| Logical sides (`margin-inline-start`, `inset-block`…) | Yes | Tested |
| Floats and `clear`, `shape-outside` | Yes | Basic shapes and pictures, `shape-margin`. Tested, compared |
| `position` | Part | Relative and absolute, tested. `fixed` stays where it is on the page and `sticky` does not move, see below |
| `z-index`, stacking contexts | Yes | Tested. An inline box with `z-index` is painted with its line |
| `overflow` | Part | Clips; there is no scrolling inside a page, see below |
| Flexbox | Yes | Tested. Items are not split between pages |
| Grid | Yes | Explicit and automatic tracks, `fr`, `minmax`, `repeat`, areas, named lines, spans, automatic placement, baseline alignment. Tested. `subgrid` counts as `none`, see below |
| Tables | Yes | Automatic and fixed layout, spans, both border models, captions, headers repeated on each page. Tested |
| Columns | Part | Balanced or filled in turn (`column-fill`), rules, `column-span: all`, continued on the next page. Tested, compared. More than two levels of columns inside columns become one |
| Lists, counters, generated content | Yes | Tested. Numbering in Latin, Greek, Roman, Armenian, Georgian, Hebrew, Japanese and Chinese, among others |
| Page breaks | Yes | `break-*`, `orphans`, `widows`; only in paged documents (Word). Tested. EPUB chapters are one continuous page |

## Text

| | State | Notes |
|---|---|---|
| Alignment, justification, indents, spacing, `white-space`, `text-transform` | Yes | Tested. Justification is line by line, not for the whole paragraph |
| Hyphenation | Part | Soft hyphens. `hyphens: auto` in Spanish, Portuguese, Galician, Italian, French, Latin, Basque and Turkish, by rules built in. Other languages, **English and German among them**, need a file, see below. Tested; not compared |
| Japanese and Chinese line breaking | Yes | Closing punctuation and small kana never start a line |
| Vertical writing | Yes | `vertical-rl`, `vertical-lr`, `sideways-*`, for the whole document or any block in it: upright kana and kanji, vertical forms, ruby, `text-combine-upright`, upright pictures. Tested. Blocks inside a horizontal page were compared; whole pages in `vertical-lr` and `sideways-*` were not. In Word documents a turned block is not split between pages |
| Right to left | Yes | The whole bidirectional algorithm, brackets and `unicode-bidi` included; Arabic, Urdu, Hebrew. Tested, compared |
| Indic scripts, Khmer, Burmese, Tibetan, Thai, Lao | Yes | Reordered and combined with the rules of the font. Tested, compared. Words of Thai, Lao, Khmer and Burmese are found with the `icu.dll` of Windows; without it, lines break only at spaces |
| Decorations, shadows, emphasis marks, small capitals | Yes | Blurred text shadows are approximate |
| Kerning, ligatures, `font-variant-*`, `font-feature-settings` | Yes | Contextual forms, old-style and tabular figures, fractions, real small capitals… when the font has them. Tested, compared |
| Accents made of several characters | Yes | Placed by the font, or by their shape if it says nothing. Compared |
| Fallback between fonts | Yes | Character by character |

### Hyphenation files

The patterns of English or German are tens of kilobytes of data with their own
licences, so they are not included. Put a file with patterns in the format of
TeX, in UTF-8, at `hyphen\<language>.txt` (`hyphen\en.txt`) next to the DLL of the
plugin and it is used; it also replaces the rules built in for its language.

## Painting

| | State | Notes |
|---|---|---|
| Borders in all styles, rounded corners, shadows, outlines | Yes | Outlines have square corners |
| `border-image` | Yes | Pictures and gradients. Tested, compared |
| Backgrounds | Yes | Several, positioned, sized and repeated; `background-clip: text`. Tested, compared |
| Gradients | Yes | Linear, radial, conic, repeating |
| `opacity`, `mix-blend-mode` | Yes | |
| 2D transforms | Yes | Tested. No 3D |
| Pictures | Yes | PNG, JPEG, GIF, BMP, SVG and WebP, by content. Animations show their first frame. Tested in part |
| `object-fit`, `object-position` | Yes | |
| `filter` | Yes | All the functions and `url()` to a filter of SVG. Tested, compared |
| `clip-path` | Yes | Basic shapes, `path()`, `url()`. Tested, compared |
| `mask` | Yes | Several pictures and gradients, `url()` to a mask of SVG. One mode and one way of combining for all of them. A picture that cannot be read hides nothing. Tested, compared |
| Animations, transitions | No | See below |

When an inline box has one of these effects, blocks and positioned boxes inside it
are painted without it.

## SVG

| | State | Notes |
|---|---|---|
| Shapes, paths, groups, transforms, `viewBox`, `use`, `symbol`, nested `svg` | Yes | Tested in part. Inside `use`, a colour equal to that of the place where the element was written is taken as inherited |
| Fills, strokes, dashes, gradients, patterns, markers | Yes | Tested, compared |
| `clipPath`, `mask`, `image`, `foreignObject` | Yes | Tested, compared |
| Text | Yes | `tspan`, anchors, positions and rotation by letter, `textLength`, `textPath`, both directions. Tested, compared |
| Filters | Part | Blur, offset, flood, composite, merge, colour matrix, component transfer, blend, drop shadow, morphology. Tested, compared. The rest is under the deliberate limits |
| `transform-origin` | Part | In percentages or words only with `transform-box: fill-box` |

## Mathematics

Presentation MathML, laid out with the `MATH` table of the font (Cambria Math in
Windows). Word equations are translated to it and go the same way. Tested,
compared; equations of Word were only looked at in a document made for it.

| | State | Notes |
|---|---|---|
| Fractions, roots, scripts on both sides, limits, accents | Yes | Bars and tildes stretch over what they cover, scripts sit as tight as in TeX; Edge does neither |
| Stretched brackets, arrows, sums and integrals | Yes | Spacing from the operator dictionary |
| `mtable`, `menclose`, `mfenced`, `mpadded`, `mphantom`, `maction`, `semantics` | Yes | Alignment, spans, lines and frame of tables. `maction` shows what is selected |
| `mathvariant`, `displaystyle`, `scriptlevel`, right to left | Yes | |
| Long equations | Yes | Break after a relation or a sum outside brackets. Not those from right to left |
| Content MathML | No | Only what `semantics` offers to be shown |
| `bevelled`, `math-style`, `math-depth`, `font-family: math`, padding and borders on parts of an equation | No | Still open |

## Deliberate limits

Not in the reader because they cannot be there, or because no document gains
anything with them.

| | Reason |
|---|---|
| Scripts | A book is not a program: running its code would be a danger and gives nothing to read |
| `:hover` `:focus` `:active` `:target` | The page is drawn once, then only shown: nothing in it changes with the pointer or the keyboard |
| `:visited` | It would tell a document what has been read elsewhere |
| Animations, transitions, `@keyframes`, SMIL, things that follow the scroll | A page being read does not move, and it costs power. What is seen is the state without them |
| Scrolling boxes, `sticky` that moves, `fixed` to the window | A page has no scrolling of its own; the reader moves whole pages |
| 3D transforms, `perspective` | No document has been thought of that needs them; flat ones apply |
| `@media print`, `@page` | The size and the margins of a page are the reader's |
| `@container`, container units | They are for components that do not know where they will be put. A chapter knows: `@media` gives the width of the page. They also force laying out every page several times |
| `@scope` | Keeps the styles of components apart; the chapters of a book have their own sheets already |
| `subgrid` | For interfaces and rows of cards; tables do that work in documents |
| Filters that invent textures or light (`feTurbulence`, `feDiffuseLighting`, `feSpecularLighting`), `feImage` | Decoration of web pages. They give nothing, the rest of the filter goes on |
| `feConvolveMatrix`, `feDisplacementMap`, `feTile` | Same. They pass on what they get, so the drawing is seen without the effect |
| Playing audio and video | It would take a player; the poster is shown |
| Patterns for hyphenating English, German… | Their size and licences; a file adds them |

Containers, scopes, `subgrid` and those filters were written, measured and taken
out again: about 24 KB in each plugin.

## Still open

Of some use in a document, nothing prevents them, not done:

- hanging punctuation and compressed spacing in Japanese and Chinese;
- justification that looks at the whole paragraph;
- `translate`, `rotate` and `scale` as properties of their own (`transform` works);
- `initial-letter`, `font-variant-alternates` (its features can be asked for with
  `font-feature-settings`);
- outlines that follow rounded corners, true blur in text shadows;
- modes and ways of combining for each mask;
- what the table of mathematics says.

## Where the reader has a say

- **Pictures** taller than the page are reduced, both sides alike, so that they
  can be seen whole. Those that filled the line are centred.
- **Dark theme**: text and background colours set by the author have their
  lightness turned around, keeping the hue. Pictures do not change; those with
  a transparent ground get light paper behind. An inline `<svg>` that begins by
  painting itself whole in a colour is a picture too.
- **Font, line height, alignment and spacing** chosen by the reader win over the
  author's in running text. Code, symbols and mathematics keep their fonts;
  headings, centred and right-aligned text keep their alignment.

## Adding a property

Add a field to `Style` (`css/style.h`; before `inherited_end` if children
inherit it) and a line to the registry in `css/props.c`: name, field, parser and
initial value. The cascade, `var()`, `inherit` and the rest work from there.
