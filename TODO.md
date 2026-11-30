# Roadmap

Status legend: [x] done, [~] partial, [ ] not started. Keep this file current.

## Done (bootstrap session)

- [x] Repo skeleton: CMake + Ninja, MIT license, README, docs/
- [x] Oracles: MathJax 3.2.2 (SVG/PNG, metrics) and LuaLaTeX + unicode-math + LM Math
      (SVG via dvisvgm, box metrics), memory-capped, per-formula timeouts, HTML report,
      `compare.py` for metric diffs (`tools/oracle/`)
- [x] Corpus: ~925 formulas in 25 feature files (`tests/corpus/`)
- [x] Tokenizer, macro expander (newcommand/def/let/DeclareMathOperator/newenvironment,
      limits), parser + AST for the target command set, 32 parser/expander tests
- [x] Font layer: HarfBuzz MATH table access, ssty, variants, assemblies, math kerning,
      Latin Modern text fonts with optical sizes, fontconfig fallback (CJK)
- [x] Layout: lists/spacing, symbols, scripts, limits, fractions, radicals, accents,
      delimiters, \big, x-arrows, braces, arrays/AMS environments, text, colors, boxes,
      cancel, phantoms/smash/laps, \not, \mathchoice, tags
- [x] SVG writer (FreeType outlines) and `otmath-render` CLI (single formula, corpus mode,
      parse-tree dump)
- [x] Tests: layout basics, corpus smoke (incl. adversarial), fuzz, golden metrics vs
      LuaLaTeX (583/761 within 0.05 em; floor 580). ASan/UBSan clean.

## Next (highest value first)

### Integration
- [ ] Wire into open-typora behind `MathRenderer` (see docs/integration.md); keep MicroTeX
      selectable until parity is confirmed
- [ ] Bundle the fonts in `fonts/` (latinmodern-math.otf + LM Roman 10/7/5 regular/bold/
      italic, sans, mono; GUST license file) and prefer them over TeX Live's
- [ ] Decide how Qt loads `.ttc` fallback faces (QRawFont has no face index)
- [ ] `LabelResolver`: wire `\ref`/`\eqref` to the document, and optional automatic
      equation numbering (MathJax `tags: 'ams'`)
- [ ] Hook the parse diagnostics into the editor (spans are byte offsets into the source)

### Coverage gaps (MathJax TeX input)
- [ ] mhchem: `\ce`, `\pu` (currently an error node). Port MathJax's mhchem state machine
      to a token-level translator producing TeX that our parser handles
- [ ] Size commands `\tiny … \Huge` in math (parsed, ignored with a warning)
- [ ] `@{...}`/`!{...}` column material in `array` (currently dropped) and `p{}` widths
- [ ] mathtools: `\cramped`, `\splitfrac`/`\splitdfrac`, `\adjustlimits`, `multlined`,
      `\mathmakebox`, `cases*` (text second column), `\shortintertext`, `\vcentcolon`-built
      colon relations (`\Coloneqq` is a single glyph now; mathtools builds it from colons)
- [ ] amscd `CD` environment
- [ ] `\raisebox`, `\raise`/`\lower`, `\moveleft`, `\vcenter`
- [ ] `\bbox`, `\enclose` (MathJax extensions), `\ketbra`
- [ ] `\uproot`/`\leftroot` inside `\sqrt[...]`
- [ ] `\overbracket`/`\underbracket` optional thickness/height arguments
- [ ] `\label` + `\tag` on `gather`/`multline` rows; `\notag` handling with auto numbering
- [ ] `\idotsint` spacing, `\dotsi`
- [ ] `\boldsymbol` for non-alphanumeric symbols (fake bold or a bold math font)
- [ ] `\mathcal` vs `\mathscr` distinction (needs a font with both, e.g. STIX Two `ss01`)

### Layout quality (use `compare.py` + `make-report.py` to find the next item)
- [ ] Integrals: ~0.09 em wider than LuaLaTeX after `\int` without scripts; check LuaTeX's
      treatment of the italic correction for large operators
- [ ] `\sideset` with limits (amsmath puts the side scripts on a `\displaystyle` operator)
- [ ] `smallmatrix` spacing (row baselines 9pt, column sep), `subarray`
- [ ] `\cancelto` geometry vs cancel.sty
- [ ] `gather` row placement, `multline` (needs a line width; currently max row width)
- [ ] Math kerning: verify the two-height rule against LuaTeX on fonts with rich kern tables
      (STIX Two, NewCM)
- [ ] `flac` (flattened accents over tall bases, FlattenedAccentBaseHeight)
- [ ] Inter-atom spacing across `\middle`
- [ ] Interline spacing between rows using MathLeading for display environments
- [ ] Line breaking of long inline formulas (TeX breaks after Rel/Bin at top level) —
      only if open-typora needs it

### Testing / tooling
- [ ] Per-feature golden thresholds (not only a global floor) so regressions in one area
      are visible
- [ ] Visual diff: rasterize ours vs LuaLaTeX and compute an image distance (resvg-js is
      available in tools/oracle)
- [ ] Golden test against a second font (STIX Two Math, NewCMMath are in TeX Live) to
      catch LM-specific tuning
- [ ] Coverage-guided fuzzing (libFuzzer target around `typeset`)
- [ ] Benchmark (formulas/second, allocation count)

## Out of scope
- Text-mode document typesetting beyond `\text{...}`
- Non-Ubuntu platforms (should be portable, but untested)
