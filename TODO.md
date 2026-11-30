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
- [x] SVG writer (FreeType outlines) and `mathset-render` CLI (single formula, corpus mode,
      parse-tree dump)
- [x] Tests: layout basics, corpus smoke (incl. adversarial), fuzz, golden metrics vs
      LuaLaTeX (583/761 at the end of phase 1). ASan/UBSan clean.

## Done (phase 2)

- [x] x-arrow check: `\xrightarrow{f}` etc. match LuaLaTeX metrics within 0.03em (the arrow is
      `max(natural arrow, label + 14mu)` exactly like amsmath; for short labels LaTeX's arrow is
      the plain one). SVG now uses `xlink:href` for QSvgRenderer compatibility.
- [x] `mathset_qt` adapter (optional, `-DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.0/gcc_64`): cached
      QPainterPaths from FreeType outlines, any scale/colour; `tests/qt` draws the whole corpus
      offscreen and matches the SVG pixel-for-pixel. Decision documented (docs/decisions.md 4a).
- [x] `OutlineCache` public API; `DisplayItem::inheritsColor` (colour-independent layout)
- [x] `Engine` (include/mathset/engine.h): thread-safe, LRU cache of `shared_ptr<const Formula>`;
      TSan-clean test
- [x] Fonts bundled in `fonts/` (LM Math + LM Roman 10/7/5, sans, mono, GUST license, README)
- [x] docs/integration.md rewritten: API shape, caching, labels, tags, threads, fonts/licence,
      CJK fallback via fontconfig
- [x] Size commands `\tiny..\Huge` (switch form; scale everything incl. em units)
- [x] `@{...}` / `!{...}` array column material
- [x] Placeholder boxes for missing arguments (`TypesetOptions::placeholderColor`)
- [x] `\ref`/`\eqref` via `TypesetOptions::resolveLabel`; `Formula::labels` reports labels + tags
- [x] Layout tuning with `tools/oracle/showbox.py` (LuaTeX `\showbox` ground truth):
      LuaTeX italic-correction rule, script packing width, text font for `\mathrm`/operators,
      array rules take no width, cfrac kern, `\colon`, smallmatrix/subarray interline glue,
      sideset, accents keep italic correction, prescripts, `\strut`, `\dotsc`.
      **Oracle agreement: 583 -> 647 / 761 within 0.05 em** (golden floor 640).

## Next (highest value first)

### Phase-2 items not finished
- [x] **mhchem `\ce`/`\pu`**: translator to TeX for the common subset (digit
      subscripts, charges, isotopes, `->`/`<-`/`<=>`/`<->`/`<=>>` with labels,
      states, bonds, stoichiometric coefficients, `\pu` numbers and units).
      Reaction arrows are 2em, matching mhchem.sty. Corpus `\ce` formulas are
      within 0.05em of LuaLaTeX. Charges after a subscript (`\ce{SO4^2-}`)
      follow mhchem v4 / MathJax staggered-flat: the charge is a superscript
      on its own `\vphantom{A}`, to the right of the subscript, not stacked
      on the same base (`layout=stacked` is ~0.45em narrower and neither
      oracle uses it). With the dcases, `\idotsint` and `\Eqqcolon`
      fixes, oracle agreement was 677 / 761; golden floor 672.
- [x] **x-arrow paddings per arrow type**: per-command `\ext@arrow` pads and
      `\arrowfill@` minimum widths in `Layouter::extArrow` (measured with `showbox.py`).
      `\xmapsto` draws a bar in the U+0037 mapstochar slot instead of the digit unicode-math
      uses. Oracle agreement 647 → 657 / 761; golden floor 650.
- [x] `dcases`/`drcases` row gap 0.16em (tall display rows; height and depth
      now match). `\idotsint` kern −5.5mu (within 0.02em). `\Eqqcolon` defined as
      `=\mkern-1.2mu\dblcolon` (it was an error node).
- [x] `\cancel` / `\bcancel` / `\xcancel` / `\cancelto` use cancel.sty's
      picture-mode slope, vcenter and raise. `\cancel{x}` is 0.716/0.034 em,
      matching LuaLaTeX. `\cancelto` is within 0.04 em (the line-font
      arrowhead is approximated as 0.25 em along the vector).
- [ ] Remaining oracle mismatch classes: `\bm`/`\boldsymbol` on a few
      multi-symbol formulas, `\mathit` words (−0.16em, text-italic kerning),
      `\mathbbm` (bbm font, not comparable), `\Coloneqq` (+0.87em; unicode-math
      uses U+2A74, which is wider here than in the LuaLaTeX run — the mathtools
      colon construction is wider still). `\varinjlim` depth.
      Known oracle artifacts (do not chase): `align*`/`gather*`/`equation*`/`multline*`
      (oracle measures differently), bare `a\over b` (oracle's \displaystyle goes in the
      numerator), `\pmod`/`\pod` (oracle not in display mode), `\mathbf{\Omega}` (missing glyph in
      the LaTeX run), unsupported commands listed below.

### Integration
- [ ] Wire into open-typora (coordinator does this; see docs/integration.md)
- [x] Automatic equation numbering: `TypesetOptions::equationNumber` (0 = off,
      so existing callers are unchanged) and `Formula::equationsUsed`.
      Unstarred equation/multline take one number; align/gather/eqnarray take
      one per row. `\notag`/`\nonumber` skip, `\tag` replaces and does not
      consume. `\label` records the number. The number is in the Engine cache key.
- [ ] Hook parse diagnostics into the editor (spans are byte offsets into the source)

### Coverage gaps (MathJax TeX input)
- [x] mathtools: `\cramped`, `\splitfrac`/`\splitdfrac`, `\adjustlimits`, `multlined`,
      `\mathmakebox`, `cases*`/`dcases*` (text second column). Still open: `\shortintertext`
- [x] amscd `CD` (`@>>>`, `@<<<`, `@VVV`, `@AAA`, `@=`, `@|`, labels). The
      LuaLaTeX oracle (unicode-math) measures this differently from amscd.sty
      (unicode-math leaves `@` inactive, so the oracle box is not amscd).
      Plain amscd puts vertical labels in `\llap`/`\rlap`, which paints `g`
      about 3.6pt left of the formula box. mathset gives those labels their
      width and the same width on the other side of the arrow, so the arrow
      stays centred on the entry and every label lies inside the box.
- [x] `\ketbra` / `\Ketbra` (MathJax braket; braket.sty has no `\ketbra`).
      `\lmoustache` / `\rmoustache` stretch from the brace assembly (Latin
      Modern Math has no U+23B0/U+23B1).
- [ ] `\raisebox`, `\raise`/`\lower`, `\vcenter`; `\bbox`, `\enclose`
- [x] `\uproot`/`\leftroot` (mu shifts on the radical index). Still open: `\overbracket` optional arguments
- [ ] `\boldsymbol` for non-alphanumerics; `\mathcal` vs `\mathscr`
- [ ] Size commands inside `\text{...}` (math-mode sizes work)

### Layout quality
- [x] Array/matrix row clearance uses TeX interline glue
      (`\baselineskip` / `\lineskip` / `\lineskiplimit`) plus the
      `\arraystretch` strut. `array.sty` zeros the three skips, so a
      pmatrix of text-style fractions abuts and matches LuaLaTeX.
      amsmath alignments use `\openup\jot` (short rows 3pt, tall rows
      `\lineskip` 4pt). `dcases` uses that openup, not a flat 0.16em gap.
      Agreement 683 / 766; golden floor 680.
- [x] Error nodes (`usesErrorColor`) can be recoloured at paint time
      (Qt `draw`/`drawFormula` argument, `SvgOptions::errorColor`) without
      re-typesetting. Default stays red. Not the formula text colour.
- [x] `-Wmissing-field-initializers` on `ColumnSpec::before`: a constructor
      instead of a partial brace initialiser. `-Wall -Wextra` release build
      is clean.
- [ ] `flac` (flattened accents over tall bases)
- [ ] Inter-atom spacing across `\middle`
- [x] `multline` / `multline*` / `multlined`: `TypesetOptions::displayWidth`
      (em). 0 uses the widest row plus `\multlinegap` (10pt) on each side.
      First row flush left, last flush right, middle rows centred. See
      docs/integration.md. `gather` still has no line-width spreading.
- [ ] Line breaking of long inline formulas (only if open-typora needs it)

### Testing / tooling
- [ ] Per-feature golden thresholds; image-distance visual diff (resvg-js available)
- [ ] Golden run against a second font (STIX Two Math / NewCMMath from TeX Live)
- [ ] libFuzzer target; benchmark

## Notes for the next agent
- Always run tools under `systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 timeout 300`;
  builds with `-j8`; never feed `adversarial.txt`/`errors.txt` to the oracles.
- `tools/oracle/showbox.py 'formula' ...` prints LuaTeX's box list — the fastest way to see
  what TeX does (kerns, glue, fonts). `compare.py out/ours tools/oracle/out/lualatex` lists
  mismatches (render ours first with `mathset-render --corpus tests/corpus --out out/ours`).
  The oracle output dirs are not committed; the metrics are in `tests/golden/`.
- When layout improves, raise `kFloor` in `tests/unit/test_layout.cpp`.
- Beware: in this environment a literal `\\;` typed in a shell command can be rewritten to `\;`;
  edit C++ string literals with the Edit tool or Python files, not inline shell.

## Out of scope
- Text-mode document typesetting beyond `\text{...}`
- Non-Ubuntu platforms (should be portable, but untested)
