# Bundled fonts

Copied unmodified from TeX Live 2025 (Ubuntu `texlive-fonts-extra`/`lm`,
`lm-math`). Total ≈ 1.9 MB.

| file | role | upstream version |
|---|---|---|
| `latinmodern-math.otf` | math font (MATH table) — required | Latin Modern Math 1.959 |
| `lmroman10-regular.otf`, `-bold`, `-italic`, `-bolditalic` | `\text`, `\textbf`, `\textit` | Latin Modern 2.005 |
| `lmroman7-regular.otf`, `-bold`, `-italic` | text in script style (optical size 7pt) | 2.005 |
| `lmroman5-regular.otf`, `-bold` | text in scriptscript style (5pt) | 2.005 |
| `lmsans10-regular.otf` | `\textsf` | 2.005 |
| `lmmono10-regular.otf` | `\texttt` | 2.005 |

License: **GUST Font License** (`GUST-FONT-LICENSE.txt`), which is the LaTeX
Project Public License 1.3c plus a non-binding request to rename modified
fonts. Redistribution in binary form inside an application is allowed; ship
the license file and the README/MANIFEST files with the fonts. Do not modify
the files (if you ever subset them, rename them as the license requests).

Only `latinmodern-math.otf` is required; missing text fonts fall back to the
math font's Latin glyphs. Everything else (CJK, other scripts) is found at
runtime through fontconfig, see `docs/integration.md`.
