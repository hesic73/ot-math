#!/usr/bin/env python3
"""Print LuaTeX's box structure (\\showbox) for formulas, to see exactly what
TeX does: kerns, glue, shifts, fonts. Ground truth for layout tuning.

usage: showbox.py [--inline] [--preamble EXTRA] 'formula' ['formula' ...]

Runs lualatex (unicode-math + Latin Modern Math, amsmath, mathtools) in a
temporary directory with a 60 s timeout. Run it under the memory cap like
every other tool here.
"""
import argparse
import re
import subprocess
import tempfile
from pathlib import Path

PREAMBLE = r"""\documentclass{article}
\usepackage{amsmath,mathtools}
\usepackage{unicode-math}
\setmathfont{latinmodern-math.otf}
\showboxdepth=100 \showboxbreadth=10000
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('formulas', nargs='+')
    ap.add_argument('--inline', action='store_true')
    ap.add_argument('--preamble', default='')
    a = ap.parse_args()
    style = r'\textstyle' if a.inline else r'\displaystyle'
    body = '\n'.join(r'\setbox0\hbox{$%s %s$}\showbox0' % (style, f) for f in a.formulas)
    tex = PREAMBLE + a.preamble + '\n\\begin{document}\n' + body + '\n\\end{document}\n'
    with tempfile.TemporaryDirectory() as d:
        Path(d, 'b.tex').write_text(tex, encoding='utf-8')
        subprocess.run(['lualatex', '-interaction=nonstopmode', 'b.tex'], cwd=d, timeout=60,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        log = Path(d, 'b.log').read_text(encoding='utf-8', errors='replace')
    blocks = re.findall(r'^> \\box0=\n(.*?)^! OK', log, flags=re.S | re.M)
    errors = re.findall(r'^! (?!OK).*$', log, flags=re.M)
    for f, b in zip(a.formulas, blocks):
        print('=== ' + f)
        for line in b.splitlines():
            if line.strip() and 'mathon' not in line and 'mathoff' not in line:
                print(line)
    for e in errors:
        print('TeX error:', e)


if __name__ == '__main__':
    main()
