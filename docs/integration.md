# Integrating mathset into open-typora

This is the proposed shape of the integration. open-typora is not modified by
this repo; the open-typora side is done separately.

## What open-typora has today

`src/render/MathRenderer.h`:

```cpp
std::shared_ptr<const Formula> math::typeset(const QString &latex, bool display, qreal pixelSize, const QColor &color);
// Formula: width(), ascent(), descent(), draw(QPainter*, origin, scale)
bool math::available();
bool math::isComplete(const QString &latex);
```

## Proposed mapping

```cpp
#include <mathset/engine.h>
#include <mathset/qt/renderer.h>

// Once per process (or per document if you want separate caches):
std::string err;
std::shared_ptr<mathset::Engine> engine = mathset::Engine::create(
    {.fonts = {.mathFont = appDir + "/fonts/latinmodern-math.otf"}}, &err);   // null => math::available() == false
mathset::qt::Renderer renderer(engine->fonts());                                 // shares the glyph path cache

// math::typeset():
mathset::TypesetOptions opt;
opt.display = display;
opt.displayWidth = display ? contentWidthEm : 0;  // 0 = natural multline width
std::shared_ptr<const mathset::Formula> f = engine->typeset(latex.toStdString(), opt);
// width/ascent/descent: f->list.width/height/depth * pixelSize (em -> px)
// draw: renderer.drawFormula(*painter, *f, origin, pixelSize * scale, color);
```

| open-typora | mathset |
|---|---|
| `available()` | `Engine::create(...) != nullptr` |
| `isComplete()` | `mathset::isComplete(latex)` (brace/env/`\left` balance, trailing `^`/`_`) |
| `typeset()` | `Engine::typeset()` → `shared_ptr<const Formula>` |
| `Formula::width/ascent/descent` | `list.width/height/depth × pixelSize` |
| `Formula::draw(painter, origin, scale)` | `Renderer::drawFormula(painter, formula, origin, pixelSize × scale, color)` |
| errors | `Formula::diagnostics` (severity, message, byte span into the source) |

`TypesetOptions::displayWidth` is the width available to `multline` and
`multlined`, in em. Leave it at 0 when the host does not know the measure:
the line is then as wide as its widest row plus one `\multlinegap` (10pt)
on each side. A positive value is the line width. The first row starts
`\multlinegap` in from the left edge and the last row ends `\multlinegap`
short of the right edge; middle rows are centred. Tags stay in
`Formula::tags` and are drawn in the margin, not inside that width.
`contentWidthEm` above is the editor's measure in em.

### Size and colour independence

A `Formula` is laid out in em and contains no pixel or colour decisions:

* **Zoom:** draw the same `Formula` with a different `pxPerEm`. No re-layout,
  no cache miss. (`pixelSize` therefore does not belong in the cache key; the
  `Engine` cache key does not contain it.)
* **Colour:** items that use the default colour have
  `DisplayItem::inheritsColor == true`; `Renderer` paints them in the colour
  passed to `draw()`. Explicit `\color{...}` content keeps its colour. So a
  theme switch needs no re-layout either. (`TypesetOptions::color` only
  matters for consumers that use `DisplayItem::color` directly, like the SVG
  writer.)
* **Error colour:** unknown commands and resource-limit messages set
  `DisplayItem::usesErrorColor`. The item's `color` stays the typeset-time
  error colour (default red, `TypesetOptions::errorColor`) so a renderer
  that ignores the flag is unchanged. `Renderer::draw` / `drawFormula` take
  an optional `errorColor` (an invalid `QColor`, the default, keeps the
  stored colour). `SvgOptions::errorColor` does the same for SVG. Neither
  path re-typesets. Errors do not follow the formula text colour.

### Handles and caching

`Engine::typeset()` returns `std::shared_ptr<const Formula>`: immutable,
cheap to copy, safe to keep after the cache evicts it. The engine keeps an LRU
of 2048 entries (configurable, `Config::cacheEntries`), keyed by source,
display/inline, colours and limits. open-typora's own `QCache` can sit on top
or be dropped.

Requests that depend on document state are cached only when the caller gives
a context number (third argument) that changes whenever that state changes:

* `TypesetOptions::macros` — a `MacroTable` shared by the formulas of a
  document (MathJax-style page-wide `\newcommand`);
* `TypesetOptions::resolveLabel` — the label → number map for `\ref`/`\eqref`.

### Labels and equation references

`Formula::labels` lists every `\label{...}` with the text of the tag it
labels (`\tag{3.1}` → `"3.1"`, row index for `align` rows). To support
`\eqref`, collect them over the document, build a map, and pass

```cpp
opt.resolveLabel = [&map](std::string_view l) -> std::optional<std::string> {
    auto it = map.find(std::string(l));
    return it == map.end() ? std::nullopt : std::optional<std::string>(it->second);
};
```

with a context number that changes when the map changes. Unresolved labels
render as `???` (MathJax) and produce a warning diagnostic. Automatic numbering is off unless `TypesetOptions::equationNumber` is set to
the next number (0, the default, matches MathJax's unnumbered default and
does not change existing callers). Unstarred `equation`, `align`, `gather`,
`multline` and `eqnarray` then consume numbers: one for `equation` and
`multline` (the multline number sits on the last line), one per row for the
others. `\notag`/`\nonumber` skip a row without consuming a number. `\tag`
replaces the number and does not consume one. `Formula::equationsUsed` is
how many numbers the formula took; the next call should pass
`equationNumber + equationsUsed`. A `\label` records that number in
`Formula::labels`, the same way it records `\tag` text. The number is part
of the `Engine` cache key.

`\ce` and `\pu` typeset a common mhchem subset (formulas, charges, isotopes,
reaction arrows, states, bonds, units) with no extra API.

### Tags

`Formula::tags` holds the boxes for `\tag`s with their baselines relative to
the formula's baseline. `drawFormula(..., tagRight)` right-aligns them at a
given x (the editor's right margin); without it they are drawn 1em after the
formula. Tags do not contribute to `list.width`.

## Threads

* `Engine`, `FontSet`, `qt::Renderer`: safe for concurrent use (internal
  caches are mutex-protected; verified with ThreadSanitizer).
* `Formula`: immutable, share freely.
* `MacroTable`: not thread-safe; one per document, not shared between
  threads during typesetting.
* A `QPainter` belongs to its thread as usual.

## Drawing: why paths instead of QRawFont (decision)

`qt::Renderer` fills cached `QPainterPath`s built from FreeType outlines
(per font index and glyph id, in em units) instead of `QRawFont` +
`QGlyphRun`:

* **Collections:** fontconfig fallbacks on Ubuntu are often `.ttc` (Noto CJK,
  `uming.ttc`) with the right face not at index 0. `QRawFont(path, size)` and
  `QRawFont::loadFromData` cannot select a face; FreeType can
  (`FontSet::faceIndex`).
* **Exactness:** the paths are the ones the SVG writer uses, so the Qt
  output equals the reference SVG pixel for pixel (tested); no hinting or
  glyph-cache rounding differences between sizes.
* **Any paint device:** vector output on PDF/printing, correct under any
  transform (rotation, fractional zoom).
* **Cost:** no hinting at small sizes (math is drawn at text size in the
  editor, where antialiased unhinted outlines look like the rest of a
  grayscale-AA UI), and filling paths is slower than blitting cached glyph
  bitmaps. The whole 925-formula corpus draws twice (12 and 37.5 px/em) in
  about 0.3 s, which is fast enough; open-typora can additionally cache the
  rendered formula as a `QPixmap` per zoom level if profiling says so.

## Fonts to ship

Ship the contents of `fonts/` (≈ 1.9 MB) with the application, e.g. under
`share/open-typora/fonts/`, and pass the math font path in
`FontConfig::mathFont`. Text fonts are found next to it automatically.

| file | needed for |
|---|---|
| `latinmodern-math.otf` | everything (required) |
| `lmroman10-{regular,bold,italic,bolditalic}.otf` | `\text`, `\textbf`, `\textit` |
| `lmroman7-{regular,bold,italic}.otf`, `lmroman5-{regular,bold}.otf` | text in sub/superscripts (optical sizes) |
| `lmsans10-regular.otf`, `lmmono10-regular.otf` | `\textsf`, `\texttt` |
| `GUST-FONT-LICENSE.txt`, `README-*`, `MANIFEST-*` | license compliance |

**License:** all of these are under the GUST Font License = LPPL 1.3c plus a
non-binding request to rename modified versions. Bundling unmodified fonts
in a (private or public) application is allowed; include the license file.
LPPL is compatible with shipping alongside MIT code; the fonts stay under
their own license.

Without the text fonts, `\text` falls back to the Latin glyphs of the math
font; without the math font, `Engine::create` fails and open-typora should
keep showing the source text (today's `available() == false` path).

## CJK and other scripts at runtime (Ubuntu)

For a character that neither the configured text font nor the math font has,
`FontSet` asks fontconfig for a scalable font containing that code point
(pattern: the character + family `serif`, so CJK prefers Noto Serif CJK /
AR PL UMing over sans), checks that the face really has the glyph, appends
the font to the set (indices are stable) and caches the decision per code
point. On a stock Ubuntu desktop this finds `fonts-noto-cjk`
(`NotoSerifCJK-Regular.ttc`, face index selected by fontconfig for the
language). If nothing is found the glyph is drawn as `.notdef`
of the text font.

To pin a fallback instead of asking fontconfig, set
`FontConfig::fontconfigFallback = false` and list fonts in the text slots,
or extend `FontConfig` with an explicit fallback list (small change in
`FontSet::Impl::fontFor`).

## Live preview

* `isComplete()` tells whether the user is still typing a construct.
* Partial input never fails: unknown commands render red, missing arguments
  render a placeholder box (as MathJax/Typora do while typing), unmatched
  `\left` closes at the end, `{` without `}` closes at the end.
* Hard limits (source 64 KiB, 10000 expansions, depth 200, 20000 cells,
  200000 nodes/items) turn the whole formula into a red message. Nothing
  throws.
