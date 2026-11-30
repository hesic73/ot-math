# Architecture

This document is for people (and agents) changing the code. Read
`decisions.md` for the *why* of the non-obvious choices.

## Pipeline

```
parse(latex)                                    src/tex/
  tokenize()        string → Token vector       tokenizer.cpp
  Expander          tokens → expanded tokens    expander.cpp (+ macros.h)
  Parser            tokens → AST (Node tree)    parser.cpp, functions.cpp, environments.cpp
layoutParsed()                                  src/layout/
  Layouter          AST → Box tree              layout.cpp, layout_parts.cpp
  Flattener         Box tree → DisplayList      typeset.cpp
toSvg()             DisplayList → SVG           src/output/svg.cpp
```

`mathset::typeset()` = `parse()` + `layoutParsed()`. Nothing throws to the
caller: parse problems become `ErrorNode`s plus `Diagnostic`s; resource
limits become a single fatal error (whole formula replaced by a red message).

## Front end (`src/tex`)

### Tokenizer (`tokenizer.cpp`, `token.h`)
TeX reading rules with fixed catcodes (no `\catcode`): control words skip
following spaces, runs of spaces collapse, a blank line becomes `\par`, `%`
comments, CR/LF handling. Invalid UTF-8 → U+FFFD (one byte at a time, so it
always terminates). Each token carries a byte `SourceSpan`.

### Expander (`expander.cpp`, `macros.h`)
A token stack (reversed vector). `next()` repeatedly expands the head token:
* definitions are *executed* here: `\newcommand/\renewcommand/\providecommand`
  (optional first argument), `\def/\gdef/\edef/\xdef` (delimited parameter
  text, `##`), `\let`, `\DeclareMathOperator(*)`, `\newenvironment`;
* user macros (`MacroTable::Impl`) and built-in TeX-level macros
  (`builtinMacros()`: `\iff`, `\pmod`, `\bmod`, `\dotsc`, …) are expanded;
* user environments expand `\begin{name}` to `\begingroup` + begin code and
  `\end{name}` to end code + `\endgroup` (as LaTeX does).

Limits (`Limits` in `parser.h`): expansion count (MathJax's 10000), token
stack size, source size. Exceeding them throws `FatalError`, caught in
`Parser::run()`. Definitions are global to the `MacroTable` (MathJax
semantics); a table can be shared across formulas of one document.

### Parser (`parser.cpp`, `functions.cpp`, `environments.cpp`)
Recursive descent, KaTeX-like. `parseList(stops)` reads atoms until a stop
token (bit set: `}`, `&`, `\\`, `\end`, `\right`/`\middle`, `$`, internal
end-of-argument sentinel) which it does not consume. `parseAtomInto` parses a
nucleus then the script loop (`^ _ ' \limits \nolimits`). Infix `\over`
family is collected per list and turned into a `FractionNode` at the end.

* Commands: `mathFunctions()` maps names to handlers `(Parser&, Token) →
  NodePtr`; symbols come from `symbols.cpp` (name → code point + atom class).
  Unknown commands → red `ErrorNode` showing `\name` (MathJax "noundefined").
* Arguments: `parseArg` (group or single nucleus), `parseOptArg`
  (`[...]`, read raw then re-parsed via a sentinel token), `parseStringArg`,
  `parseDimenArg`, `parseColorArg`, `parseTextArg` (text mode).
* Fonts: `\mathbf` etc. set `Parser::font`; `makeSymbol` resolves it into a
  `MathVariant` on each `SymbolNode` (letters/digits/Greek only).
* `\color{c}` is the LaTeX switch form: it wraps the *rest of the current
  list* in a transparent `ColorNode`.
* Environments: one generic array parser (`parseEnvironment`) configured per
  environment by `EnvSpec` → `ArrayNode` (column pattern, cell style, column
  separation, stretch, row gap, delimiters). `\tag`/`\label`/`\notag` attach
  to the current row of display environments, else to the formula.
* Depth limit (`maxDepth`) is checked on every group/argument/command, node
  count limit in `make<T>()`, cell count per array.

### AST (`include/mathset/ast.h`)
`Node` subclasses with a `kind` tag and `as<T>()`. Each node has an
`atomClass()` used for spacing. Scripts are a `ScriptsNode` wrapping the base
(with optional pre-scripts and a `LimitsMode`). `dump()` prints an
S-expression used by the parser tests, e.g. `\frac12` → `[(frac ord:1 ord:2)]`.

## Fonts (`src/font`)

* `OtFont`: one HarfBuzz face/font at upem scale; returns everything in em.
  MATH constants, italic correction, top-accent attachment, math kerning,
  size variants and glyph assemblies, `ssty` substitution (shaped with the
  `math` script; cached), text shaping.
* `FontSet`: font 0 is the math font; LM Roman text fonts (regular, bold,
  italic, bold-italic, sans, mono, and 7pt/5pt optical sizes for scripts) are
  derived from the math font location unless configured; fontconfig finds
  fallback fonts per code point (cached) and appends them. Indices are stable,
  so display lists can refer to fonts by index.
* `applyVariant()`: (code point, `MathVariant`) → Mathematical Alphanumeric
  Symbols, including the Letterlike holes (ℎ, ℬ, ℭ, ℝ, …) and Greek.

## Layout (`src/layout`)

`Box` (box.h): width/height/depth, kind (container, glyph, rule, line,
frame), children at (x, y) with y down, optional color override, plus math
metadata for single glyphs (italic correction, top accent, math-kern font).
Boxes are immutable and shared (`shared_ptr<const Box>`).

`Layouter` implements TeXbook Appendix G with OpenType parameters:

| construct | function | rules / constants |
|---|---|---|
| lists, spacing | `layoutSeq` | rules 5, 6 (Bin→Ord), spacing table p. 170 in mu of the current style |
| symbols | `symbol`, `charBox` | variant mapping, `ssty` in scripts, rule 17 italic correction, large operators: display variant ≥ DisplayOperatorMinHeight, centered on the axis (rule 13) |
| scripts | `scripts` | rule 18 with Superscript*/Subscript* constants, math kerning at two heights, SpaceAfterScript, pre-scripts |
| limits | `scripts` | rule 13a with UpperLimit*/LowerLimit*, italic correction split |
| fractions | `fraction` | rule 15 with Fraction*/Stack* constants; explicit thickness → 3t/t gaps; null-delimiter space; genfrac delimiters 2.40/1.01 em |
| radicals | `radical` | rule 11 with Radical* constants, degree with kern before/after and bottom-raise percent |
| accents | `accent` | rule 12: AccentBaseHeight, attachment points, wide variants or exact-width assemblies; non-attached stretchy constructions stacked on ink |
| over/underline | `overline` | Overbar*/Underbar* constants |
| delimiters | `delimiter`, `leftRight`, `bigDelim` | rule 19 (delimiterfactor 901, shortfall 0.5em), `\middle`, amsmath `\big` sizes |
| stretchy | `stretch`, `assemble` | first size variant whose ink (vertical) or advance (horizontal) reaches the target; else assembly with extender repetition and overlap distribution |
| x-arrows | `extArrow` | amsmath `\ext@arrow`: per-arrow pad (mu) and `\arrowfill@` minimum width |
| arrays | `array` | struts 0.84/0.36 em × arraystretch, column separation per environment, rules, vertical centering on the axis or [t]/[b], row tags |
| text | `text`, `textRun` | HarfBuzz shaping per font run with fallback |

`typeset.cpp` flattens the box tree into `DisplayList` items (paint order =
tree order; colors inherited) and produces `PlacedTag`s for `\tag`.

## Coordinates and units

Everything is in em of the base font size. The display list origin is the
left end of the baseline, y grows downwards. `DisplayItem::size` is the glyph
scale (0.7 in scripts, etc.). Explicit dimensions: `mu` scale with the style,
other units (`em`, `pt`, …) do not (TeX semantics; 1em = 10pt).

## Corpus format (`tests/corpus/*.txt`)

UTF-8, one formula per line; `#` comment lines and blank lines are ignored;
a leading `@inline ` means text style. Formula id = `<stem>-<NNN>` (1-based
index among formula lines, zero padded). The oracles skip `adversarial.txt`
and `errors.txt`; our tests run them.

## Tests

`tests/unit` uses a tiny in-repo harness (`check.h`): `TEST(name)`,
`CHECK`, `CHECK_EQ`, `CHECK_NEAR`; `mathset-unit-tests [substring]` runs a
subset. Layout tests skip themselves if no math font is found. The golden
test compares against `tests/golden/lualatex-metrics.json` and fails if
fewer than a floor of formulas are within 0.05 em — raise the floor
(`kFloor` in `test_layout.cpp`) when layout improves.
