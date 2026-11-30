# Reference oracles

Two independent reference renderers for the formula corpus in `tests/corpus/`, plus an HTML
report that puts mathset's output next to them:

| script | engine | output |
|---|---|---|
| `render-mathjax.mjs` | MathJax 3.2.2 (`mathjax-full`), TeX input, SVG output | `<out>/<id>.svg` (+ optional `.png`), `<out>/index.json` |
| `render-lualatex.py` | LuaHBTeX + `unicode-math` + Latin Modern Math, `dvisvgm` | `<out>/<id>.svg`, `<out>/index.json`, `<out>/logs/` for failures |
| `make-report.py` | — | side-by-side `report.html` with metric deltas |

LuaLaTeX is the closer reference for **metrics** (it is real TeX with an OpenType math font,
like mathset). MathJax is the broader reference for **command coverage** (it is what Typora
uses) but its fonts and some layout rules differ from TeX (see "Known differences").

## Safety: always run under a memory cap

A MathJax run over `tests/corpus/adversarial.txt` once reached 26 GB RSS and took the machine
down. Both renderers therefore:

* **skip `adversarial.txt` and `errors.txt` by default** (hard-coded `EXCLUDED` list in each
  script; `--include-excluded` overrides it — don't, unless you also use the cap below);
* render **one formula at a time per worker** with a **per-formula wall-clock timeout**, killing
  the worker (MathJax: `SIGKILL` of a forked child process with its own
  `--max-old-space-size=768` heap; LuaLaTeX: `SIGKILL` of the lualatex/dvisvgm process group),
  recording the formula as an error and carrying on;
* use at most 4 parallel workers by default (lualatex hard max 4, MathJax `--jobs` max 8).

Still, run every invocation inside a cgroup memory cap plus an overall timeout:

```sh
CAP="systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 timeout 900"
```

(exit status 137 means the cap killed it). In zsh use `${=CAP}` to word-split the variable.

## Setup

```sh
cd tools/oracle
source ~/.nvm/nvm.sh
npm ci                      # mathjax-full 3.2.2, @resvg/resvg-js 2.6.2 (PNG only)
```

LuaLaTeX side needs (Ubuntu): `texlive-luatex texlive-latex-extra texlive-science
texlive-fonts-extra` (for `lm-math`, `mhchem`, `braket`, `bbm`, `cancel`, `mathtools`,
`extpfeil`, `arydshln`, `standalone`), `dvisvgm`, and `fonts-noto-cjk` for `\text{漢字}`.
Python is stdlib only (3.8+).

## Commands

All from `tools/oracle/`:

```sh
# MathJax over the corpus (~1 s for ~800 formulas; with --png a few seconds)
$CAP node --max-old-space-size=2048 render-mathjax.mjs --corpus ../../tests/corpus --out out/mathjax [--png]
#   [--filter scripts,fractions] [--timeout 10000 (ms)] [--jobs 4] [--no-shims] [--include-excluded]

# one formula: SVG on stdout, metrics JSON on stderr, exit 1 on a TeX error
$CAP node --max-old-space-size=2048 render-mathjax.mjs --tex '\frac{a}{b}' [--inline] > frac.svg

# LuaLaTeX over the corpus (~1 s per formula per worker; ~200 s for ~800 formulas with 4 workers)
$CAP python3 render-lualatex.py --corpus ../../tests/corpus --out out/lualatex
#   [--filter a,b] [--jobs 4] [--timeout 15 (s)] [--keep] [--include-excluded]

# one formula: writes <out>/single.svg, prints the index entry as JSON
$CAP python3 render-lualatex.py --tex '\frac{a}{b}' [--inline] --out out/lualatex-single

# report (ours = any directory of <id>.svg + optional index.json in the same shape)
python3 make-report.py --ours ../../build/corpus-out --ref out/mathjax --ref2 out/lualatex \
    --out out/report.html [--tol 0.05]
```

`--filter` matches file stems (exact or substring, comma-separated). With `--filter`, the new
entries are **merged** into an existing `index.json` (by id) instead of replacing it, so a
partial re-run keeps the rest of the index.

`out/` is git-ignored; regenerate it locally.

## Corpus format and ids

`tests/corpus/*.txt`, UTF-8, one formula per line; lines that are blank or start with `#` are
ignored; a leading `@inline ` makes the formula inline (text style), otherwise it is display
style. The id is `<file stem>-<NNN>`, NNN = 1-based index among the formula lines of that
file, zero-padded to 3 digits (`fractions-001`). `line` in `index.json` is the 1-based
physical line number.

## index.json

An array, one object per formula, in corpus order:

| key | meaning |
|---|---|
| `id`, `file`, `line`, `tex`, `display` | from the corpus |
| `ok` | rendered without a TeX error |
| `error` | `null` or the error message(s) (`; `-joined; LuaLaTeX: first `! ` lines with `l.N` context) |
| `width`, `height`, `depth` | **em**, height above / depth below the baseline; `null` if unavailable |
| `width_ex`, `height_ex`, `valign_ex` | raw ex values (see below) |
| `metric_source` | how the metrics were obtained (see below) |
| `shims` | approximation macros the formula used (see "Shims") |
| MathJax only: `png_error` | rasterisation problem, if `--png` |
| LuaLaTeX only: `width_pt`, `height_pt`, `depth_pt`, `em_pt`, `ex_pt`, `seconds`, `svg_error` | raw TeX dimensions |

Even when `ok` is false an SVG is usually written (MathJax: the red error box; LuaLaTeX:
whatever TeX produced after error recovery), and its metrics are those of that output.

### How MathJax metrics are derived

MathJax's SVG output (`fontCache: 'none'`, so the file is self-contained with glyphs as
paths) has an outer `<svg>` with

* `viewBox="minX minY W H"` in units of **1/1000 em**, with the baseline at y = 0 (y grows
  downward), so `minY = -height`;
* `width="…ex" height="…ex" style="vertical-align: …ex"` computed from the same box using
  MathJax's TeX-font x-height of **0.442 em** (`1ex = 0.442em`).

We use the viewBox (`metric_source: "viewBox"`), which is exact to 0.001 em:

```
width  = W / 1000
height = -minY / 1000
depth  = (H + minY) / 1000
```

and copy the raw attributes into `width_ex` (`width` attr), `height_ex` (`height` attr = total
height + depth) and `valign_ex` (vertical-align = −depth in ex).

Display formulas with an equation tag/number (`\tag`, numbered `align`/`equation`/…) are
emitted with `width="100%"`, `min-width: …ex` and no viewBox. For those
(`metric_source: "ex-attrs"`) we use `width = min-width·0.442` (formula + tag, so not
comparable), `depth = −vertical-align·0.442`, `height = height_attr·0.442 − depth`, rounded
to MathJax's 0.001 ex.

MathJax's box is its own bounding box (glyph boxes from its font tables, not ink). It renders
characters absent from its fonts (CJK, many Unicode symbols) as `<text>` with *estimated*
widths, so metrics of such formulas are rough.

### How LuaLaTeX metrics are derived

Each formula is its own `lualatex` run (10pt `standalone` document, `unicode-math`,
`\setmathfont{latinmodern-math.otf}`; preamble in the script). Three modes
(`metric_source`):

* `hbox` (inline formulas and ordinary display formulas): `\setbox0\hbox{$\displaystyle …$}`
  (`$…$` for `@inline`), then `\wd0`, `\ht0`, `\dp0` are written to the log. This is the TeX
  box of the formula itself, without the display's surrounding glue.
* `display-vbox` (formulas containing a top-level `align*`/`gather*`/`multline*`/… or
  `\label`, `\notag`, `\begin{split}` outside an `aligned`-like env, which need a real
  display): the formula is typeset as a display (`equation*` wrapper if it has no
  environment of its own) inside a `\vbox{\hsize=345pt …}` with all display skips zeroed.
  Width = horizontal **ink** extent of that box (a Lua node walk over glyphs and rules,
  honouring glue stretch/shrink), since display lines are `\hsize` wide. The vbox is then
  `\vcenter`ed on the math axis, so height + depth = the vertical size LaTeX allots
  (including row struts), split around the axis the same way as `aligned` and MathJax tables.
* `tagged (metrics null)`: display formulas with `\tag` or a numbered environment. The SVG is
  produced (tag included) but width/height/depth are `null`, since the tag position depends on
  the line width.

Units: `em = \fontdimen6\textfont2` (quad of the 10pt math font = 10pt),
`ex = \fontdimen5\textfont2` (x-height, 4.31pt for Latin Modern Math). Then
`width = wd/em`, `height = ht/em`, `depth = dp/em`, `width_ex = wd/ex`,
`height_ex = (ht+dp)/ex`, `valign_ex = −dp/ex` (same meaning as MathJax's attributes).

SVG: the box is shipped out on a `standalone` page with a 1pt border (3pt for display-vbox),
compiled to PDF and converted by `dvisvgm --pdf --no-fonts` (glyphs as paths). The page size
is therefore box + border and must not be used for metrics; use `index.json`.

### Report

`make-report.py` takes the union of ids from all directories (index entries plus stray
`<id>.svg`), shows the TeX source, each SVG via a **relative** `<img src>` (keep the report
next to/above the dirs), each side's metrics/errors, and `ours − ref` for width/height/depth
for each reference; |Δ| > `--tol` em (default 0.05) is highlighted. Missing → "missing". A
select box filters by corpus file and a checkbox shows only rows over tolerance (inline JS).

## PNG

`render-mathjax.mjs --png` also writes `<id>.png` at 40 px/em via `@resvg/resvg-js` (prebuilt
binary from npm, no system deps; `rsvg-convert` is not installed). `currentColor` becomes
black on white; system fonts are loaded only for SVGs containing `<text>` (CJK fallback:
Noto Serif CJK SC); images over 16384 px or 64 Mpx are skipped with `png_error`. The LuaLaTeX
oracle produces SVG only.

## Shims

Approximations used so that the corpus renders on both engines; every formula that uses one
lists it in `shims`:

* MathJax (`--no-shims` disables): `\bm{x}` → `\boldsymbol{x}`; `\mathbbm{x}` → `\mathbb{x}`;
  `\vcentcolon` → `\mathrel{\vcenter{:}}` (missing from MathJax 3.2's mathtools).
* LuaLaTeX (unicode-math breaks or lacks these): `\boldsymbol`/`\bm` → `\symbfit`; `\square`,
  `\blacksquare`, `\Box`, `\Diamond`, `\lozenge`, `\blacklozenge`, `\circlearrowleft/right`,
  `\lhd`, `\rhd`, `\unlhd`, `\unrhd`, `\leadsto`, `\thicksim`, `\thickapprox`, `\degree`,
  `\circledR`, `\circledS`, `\yen` → nearest unicode-math symbols.
  `\DeclareMathOperator` in the formula body (MathJax allows it; LaTeX is preamble-only) →
  equivalent `\newcommand…\operatorname` (`DeclareMathOperator-in-body`).
  Names a formula `\newcommand`s are first `\let` to `\relax`, mirroring MathJax's fresh
  per-formula macro state (e.g. `\newcommand{\set}` despite braket.sty's `\set`).

## Excluded files and corpus formulas the oracles reject

Excluded by default: `adversarial.txt`, `errors.txt`.

MathJax 3.2.2 (all packages except `noerrors`/`noundefined`, `tags: 'ams'`) accepts every
formula in the non-excluded corpus.

LuaLaTeX rejects these (MathJax-only extensions; left in the corpus on purpose):

| id | formula | reason |
|---|---|---|
| braket-016 | `\ketbra{a}{b}` | MathJax braket extension; braket.sty has no `\ketbra` |
| colors-boxes-005 | `\color{#ff8800}{x}` | MathJax `#rrggbb` colour syntax; xcolor needs `[HTML]{FF8800}` |
| colors-boxes-024, -025 | `\bbox[…]{x}` | MathJax-only `bbox` extension |
| colors-boxes-026, -027 | `\enclose{…}{…}` | MathJax-only `enclose` extension |
| mhchem-014, -015 | `\pu{…}` | `\pu` is MathJax-mhchem only (mhchem.sty 4.10 lacks it) |

## Known differences between the two oracles

On the ~770 formulas where both give metrics, the median Δ is 0 but MathJax and LuaLaTeX
differ by > 0.05 em in width for about half of them, mostly because MathJax uses its own TeX
fonts and approximations, not Latin Modern Math. Largest systematic ones:

* `\overrightarrow` & co.: MathJax ≈ 0.6 em taller (`\underrightarrow`: deeper).
* Runs of adjacent relations/arrows (`\to \gets …`): MathJax wider.
* `\xrightarrow` family, `\stackrel`/`\overset`, `\varlimsup`/`\varinjlim`: LaTeX wider.
* `\iiint`, `\iiiint`, `\idotsint`: MathJax ≈ 0.5–0.65 em wider.
* `\frac`: MathJax adds ≈ 0.1 em more side padding than `\nulldelimiterspace`.
* `amscd`: very different.
* CJK/Unicode text: MathJax widths are estimates.
* Tagged/numbered displays: MathJax width includes the tag; LuaLaTeX metrics are null.
