# ot-math

A LaTeX math typesetter in C++20, written to replace MicroTeX in
[open-typora](../open-typora). Goal: MathJax-level command coverage with
TeX-quality output, driven by an OpenType MATH font (Latin Modern Math by
default). Math only — no text-mode document typesetting beyond `\text{...}`.

```
LaTeX ──tokenizer──▶ tokens ──macro expander──▶ tokens ──parser──▶ math AST
      ──layout (TeXbook App. G + OpenType MATH)──▶ boxes ──flatten──▶ display list
                                                                      │
                                       open-typora draws it with Qt ◀─┤
                                         the SVG writer (tests/CLI) ◀─┘
```

The library (`otmath`) has **no Qt dependency**. It needs HarfBuzz (MATH
table, shaping), FreeType (outlines, SVG writer only) and fontconfig
(fallback fonts for CJK in `\text`).

## Status

* Front end: complete for the target command set (MathJax TeX input: base,
  ams, newcommand, boldsymbol, color, cancel, braket, common mathtools).
  User macros with `\newcommand`/`\def` (delimited parameters)/`\let`/
  `\DeclareMathOperator`/`\newenvironment`, all bounded by resource limits.
* Layout: scripts (with math kerning), limits, fractions/stacks/genfrac,
  radicals with degrees, accents (attachment points, wide/stretchy, dotless
  i/j), `\left\middle\right` and `\big` sizes from size variants and glyph
  assemblies, extensible arrows, over/under braces, arrays and all AMS
  alignment environments with rules, colors, boxes, cancel, phantoms,
  `\text` with HarfBuzz shaping and fontconfig fallback, `\tag`.
* 677 of 761 comparable corpus formulas match LuaLaTeX's box metrics within
  0.05 em (see `tests/golden`, `tools/oracle/compare.py`).
* Optional Qt adapter (`otmath_qt`) and a cached, thread-safe `Engine`.
* mhchem: a common subset of `\ce` and `\pu` (formulas, charges, isotopes,
  reaction arrows, states, bonds, units). Not yet: amscd, a few mathtools
  commands. See [TODO.md](TODO.md).

## Build

Ubuntu, CMake ≥ 3.24, Ninja, GCC ≥ 13 (C++20):

```sh
sudo apt install libharfbuzz-dev libfreetype-dev libfontconfig-dev texlive-fonts-extra  # or texlive-full
cmake -S . -B build -G Ninja
ninja -C build -j8
ctest --test-dir build --output-on-failure      # or: build/tests/otmath-unit-tests [filter]
```

The default math font is found at configure time (`fonts/latinmodern-math.otf`
if bundled, else TeX Live's copy); override with `-DOTMATH_DEFAULT_MATH_FONT=`,
the `OTMATH_MATH_FONT` environment variable, or `FontConfig::mathFont` at
runtime. Latin Modern Roman text fonts are looked up next to it.

Sanitizer build: `cmake -S . -B build-asan -G Ninja -DOTMATH_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug`.

**Run every test/CLI/oracle process under a memory cap** (the machine is
shared and adversarial inputs exist):

```sh
systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 timeout 300 <cmd>
```

## Command line

```sh
build/otmath-render 'x = \frac{-b \pm \sqrt{b^2-4ac}}{2a}' > out.svg
build/otmath-render --inline --px 32 --debug --diag '\sum_{i=1}^n i'  > out.svg   # box + baseline, metrics on stderr
build/otmath-render --dump '\frac{a}{b}'                                          # parse tree
build/otmath-render --corpus tests/corpus --out out/ours                          # every corpus formula + index.json
```

## Comparing with the oracles

```sh
build/otmath-render --corpus tests/corpus --out out/ours
python3 tools/oracle/compare.py out/ours tools/oracle/out/lualatex     # needs an oracle run, or:
# the committed metrics: tests/golden/{lualatex,mathjax}-metrics.json (used by the unit tests)
python3 tools/oracle/make-report.py --ours out/ours --ref tools/oracle/out/mathjax \
        --ref2 tools/oracle/out/lualatex --out out/report.html        # side-by-side HTML
```

See [tools/oracle/README.md](tools/oracle/README.md) for running MathJax and
LuaLaTeX themselves.

## Using the library

```cpp
#include <otmath/otmath.h>

auto fonts = otmath::FontSet::load();            // nullptr + error string on failure
otmath::TypesetOptions opt;
opt.display = true;
otmath::Formula f = otmath::typeset(*fonts, "\\int_0^1 x^2\\,dx", opt);
// f.list.width/height/depth in em; f.list.items: glyphs (font index + glyph id),
// rects, lines, frames, in paint order, y axis pointing down, origin on the baseline.
// f.tags: \tag boxes to place at the right margin; f.diagnostics: errors.
```

Integration notes for open-typora (Qt drawing, caching, threads):
[docs/integration.md](docs/integration.md).

## Repository layout

| path | contents |
|---|---|
| `include/otmath/` | public headers: `otmath.h` (typeset), `parser.h`, `ast.h`, `display_list.h`, `fonts.h`, `svg.h` |
| `src/tex/` | tokenizer, macro expander, symbol tables, parser, command handlers, environments, colors |
| `src/font/` | HarfBuzz wrapper (`OtFont`), `FontSet` (fallbacks), math alphanumeric mapping |
| `src/layout/` | box model, layout engine (`Layouter`), flattening to the display list |
| `src/output/` | SVG writer |
| `tools/render/` | `otmath-render` CLI |
| `tools/oracle/` | MathJax and LuaLaTeX reference renderers, report and metric comparison |
| `tests/corpus/` | ~900 formulas by feature (format in `docs/architecture.md`) |
| `tests/golden/` | oracle box metrics used by the regression test |
| `tests/unit/` | unit tests (self-contained harness, no external framework) |
| `docs/` | architecture, design decisions, integration |

## License

MIT, see [LICENSE](LICENSE). Latin Modern fonts are under the GUST Font License
(not bundled yet; `fonts/` is reserved for them).
