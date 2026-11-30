# Design decisions

Decisions that a reviewer may want to revisit. Each lists the alternative
and why it was not taken.

## Architecture

1. **Followed the proposed architecture** (tokenizer → expander → parser →
   AST → Appendix G layout on the OpenType MATH table → display list). No
   concrete reason to deviate was found.
2. **Scripts as a wrapper node** (`ScriptsNode{base, sup, sub}`, KaTeX
   style) instead of sup/sub fields on every noad (TeX style). Equivalent for
   layout (rule 18a's "is the nucleus a character" is `Box::isChar`), simpler
   parser. Pre-scripts (`\sideset`, `\prescript`) live on the same node.
3. **Box tree then flatten**: boxes are immutable `shared_ptr`s with child
   offsets; the display list is produced in one pass. Cheap enough (whole
   corpus of ~900 formulas lays out in ~0.3 s including SVG writing).
4. **Display list in em with y down**, glyphs referenced by (font index,
   glyph id). Layout is size- and colour-independent: renderers scale at draw
   time, and items flagged `inheritsColor` take the paint-time colour.
4a. **Qt draws glyphs as cached `QPainterPath`s from FreeType outlines**
   (`mathset_qt`), not `QRawFont`/`QGlyphRun` (resolves the former open
   question about `.ttc` faces): `QRawFont` cannot pick a face index inside a
   font collection, which breaks CJK fallbacks from fontconfig on Ubuntu;
   paths are exact (Qt output equals the SVG pixel for pixel), transform- and
   device-independent (PDF/print). Costs: no hinting, path filling is slower
   than glyph-bitmap blits; measured fast enough (corpus at two sizes in
   ~0.3 s). The outlines are public (`OutlineCache`) so other renderers can
   share them.
4b. **`Engine`** is the recommended entry point: thread-safe, LRU cache of
   `shared_ptr<const Formula>`. Document-dependent requests (macro table,
   label resolver) are cached only under a caller-supplied context number.
5. **Tags are returned separately** (`Formula::tags` with baselines), not
   placed: only the consumer knows the line width.
6. **No exceptions across the API.** Internally the parser throws
   `FatalError` for resource limits and the layouter `LayoutLimit`; both are
   caught at the entry points.
7. **No test framework dependency** (none installed, no network): a 100-line
   harness in `tests/unit/check.h`.

## TeX vs MathJax semantics (where they differ we chose TeX/LaTeX)

8. **Macros are global per `MacroTable`** (MathJax), not group-local (TeX).
   Users write MathJax-style documents. `\def` inside braces therefore leaks.
9. **`\color{c}` is a switch** (LaTeX and MathJax 3), so `\color{red}{x}y`
   colors both x and y. MathJax 2's two-argument form is not emulated.
10. **Explicit `em`/`pt` spaces do not scale in scripts** (TeX: em is the
    text font's quad). MathJax scales them. `mu` scales in both.
11. **`\pmod` uses `\mathchoice`** like MathJax (18 mu in display). The
    LuaLaTeX oracle measures display formulas as `\hbox{$\displaystyle …$}`,
    where amsmath's `\if@display` is false (8 mu), so `\pmod` formulas differ
    from the oracle by 10 mu. Our behaviour matches a real `\[ … \]`.
12. **`\ref`/`\eqref` resolve through a caller-supplied `LabelResolver`**;
    unresolved ones show `???` (MathJax) with a warning. `Formula::labels`
    reports `\label`s with their tag text so the caller can build the map.
12a. **Automatic equation numbers are opt-in** (`equationNumber == 0` by
    default, so a caller that only uses `\tag` is unchanged). The counter
    lives with the caller: `Formula::equationsUsed` is how many numbers the
    formula consumed. `\tag` does not consume a number; `\notag` skips the
    row. `multline` numbers only its last line, as amsmath does.
13. **`\\` outside an environment is ignored** with a warning (MathJax
    renders nothing for it in inline math). Multi-line top-level displays
    need `gathered`/`aligned`.

## Layout parameters chosen empirically against LuaLaTeX

The LuaLaTeX oracle (LuaHBTeX + unicode-math + Latin Modern Math) is the
reference for metrics. Where LuaTeX's OpenType math deviates from a literal
reading of Appendix G, we followed LuaTeX:

14. **Superscript/subscript baseline drops use the current style's
    constants**, not the script style's (rule 18a says script font). Fixed
    ~0.07 em errors on integrals.
15. **Large operators with `\nolimits`**: superscript at the advance width,
    subscript pulled left by the italic correction (TeX adds δ to the sup
    instead; the OpenType convention differs).
16. **Italic correction (rule 17) as LuaTeX does it**: inserted only between
    a character and a following character noad (`fx`, `f(`, `f+`), not at the
    end of a list and not before boxes (`P\left(`, fractions). Verified with
    `\showbox` in LuaLaTeX. Scripts: the box width is where the scripts end
    (nucleus + kern + scripts, as TeX packs it), so `\iiint_V` is narrower than
    the operator glyph.
16a. **`\mathrm`, `\mathit` and operator names use the text font** (LM Roman,
    shaped as one word with kerning), as LaTeX's `\operator@font` does; other
    alphabets (`\mathbf`, `\mathbb`, …) use the math font's alphanumerics.
17. **Vertical size variants are chosen by ink height+depth**, not the MATH
    table's advance. This reproduces TeX's choice (e.g. display `\binom`
    picks the 3.0 em parenthesis).
18. **Generalized-fraction delimiter sizes 2.40 em (display) / 1.01 em**
    (TeX's σ20/σ21 are 2.39/1.01; 2.40 reproduces LuaTeX's variant choice
    with LM Math — revisit for other fonts).
19. **Horizontal stretchy constructions use an exact-width assembly** when
    the assembly can be that small (LaTeX's `\rightarrowfill` behaviour)
    instead of jumping to the next pre-built variant.
20. **Over/under stretchy arrows are combining accents** (U+20D7, U+20D6,
    U+20E1, U+20EF, …) as unicode-math does, not stacked arrows; braces and
    brackets are stacked with a 0.1 em gap measured on the glyph ink.
21. **`\big`…`\Bigg`** follow amsmath: `\left d \vcenter to X{} \right.`
    with X = 1.2 em × {1, 1.5, 2, 2.5}, sized by rule 19.
22. **mhchem** is a translator to TeX (`src/tex/mhchem.cpp`), not a second
    layout path. It covers the common `\ce`/`\pu` subset and emits the same
    subscript construction mhchem uses (`\vphantom{A}_{\smash[t]{…}}`).
    Reaction arrows are `\mharrow`, a 2em `\ext@arrow`, because mhchem.sty
    stretches `\arrowfill@` to 2em rather than using `\longrightarrow`.
    A charge after a subscript (`\ce{SO4^2-}`) is a second superscript atom
    (`{\vphantom{A}}_{\smash[t]{4}}{\vphantom{A}}^{2-}`), not a script on the
    same base. That is mhchem v4's default `layout=staggered-flat` and
    MathJax mhchem's texify output when `dType` is not `kv`. The `2−` sits
    to the right of the `4`. `layout=stacked` (the charge directly above the
    subscript) is about 0.45em narrower and is not what either oracle loads.

22b. **x-arrows** follow amsmath `\ext@arrow`: labels as limits of the arrow.
    The pad is not always 14mu. Each command passes its own left/right mu
    (`\xrightarrow` 5+9, `\xLeftrightarrow` 5+5, extpfeil `\xtwoheadrightarrow`
    40+0, `\xmapsto` 9+9) and the arrow is never narrower than that command's
    `\arrowfill@` (so `\xleftrightarrow` is 1.222em, not the 1em ↔ glyph).
    `\xLeftarrow`/`\xRightarrow`/`\xLeftrightarrow` wrap the label in `\ `,
    which still builds a limit when the user argument is empty. The arrowfill
    is `\displaystyle` even in a subscript. `\mapstochar` under unicode-math is
    the U+0037 slot; we keep its advance and height but draw a bar, so the box
    matches LuaLaTeX without painting a digit.
23. **Script text uses LM Roman 7/5** (optical sizes), as LaTeX does.
24. **Array struts** are LaTeX's `\strutbox` (8.4pt/3.6pt) × arraystretch;
    `aligned`/`split` pair separation 1 em (amsmath `\minalignsep`), display
    `align` 2 em (LaTeX spreads pairs over the line; we don't know the width).
24a. **Row separation is TeX interline glue** (TeXbook p. 78): the gap is
    `\baselineskip - prevdepth - height`, or `\lineskip` when that is
    strictly below `\lineskiplimit`. `array`/`matrix`/`cases` follow
    array.sty and set all three skips to 0, so rows abut — a pmatrix of
    text-style fractions matches LuaLaTeX with no extra 1pt. amsmath
    `\spread@equation` is `\openup\jot` (15pt / 4pt / 3pt), so a short
    `aligned` row keeps a 3pt gap and a display fraction takes the 4pt
    `\lineskip`. `dcases` uses that openup and a normal strut, not
    `cases`'s `\arraystretch` 1.2. `smallmatrix`/`subarray` stay strut-less
    with their own skips.

## Known approximations

* `\boldsymbol` on non-alphanumerics: no bold math font; symbols stay regular
  (MathJax uses a bold font). A fake-bold flag in the display list could be
  added.
* `\mathcal` and `\mathscr` map to the same Unicode script alphabet; LM Math
  has no roundhand/calligraphic distinction via `ss01`.
* `\middle` splits the `\left…\right` body into separately laid-out pieces,
  so inter-atom spacing across a `\middle` is lost (only matters for Bin/Rel
  neighbours).
* `\cancel` strokes extend 0.05 em beyond the box (cancel.sty measures
  differently; height differs from LuaLaTeX by ~0.2 em).
* A missing argument (`\frac{a}`, `x^`) renders a grey placeholder box
  (`TypesetOptions::placeholderColor`) for live preview; MathJax would reject
  the whole formula. Empty groups (`{}`) are valid TeX and stay empty.
