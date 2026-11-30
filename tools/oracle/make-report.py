#!/usr/bin/env python3
"""Side-by-side HTML comparison of mathset output against the reference oracles (stdlib only).

    python3 make-report.py --ours ../../build/corpus-out --ref out/mathjax [--ref2 out/lualatex] \
                           --out report.html [--tol 0.05]

Each DIR holds <id>.svg files and (optionally) an index.json array of entries
{id, file, line, tex, display, ok, error, width, height, depth, ...} with metrics in em, as
written by render-mathjax.mjs / render-lualatex.py. One table row per id (union of all
indices, plus any <id>.svg without an index entry). For every reference, the row shows
ours - ref for width/height/depth; |delta| > --tol em is highlighted. Images are linked by
paths relative to the report file, so keep the report next to (or above) the output dirs.
"""

import argparse
import html
import json
import os
import re
import sys
from pathlib import Path

METRICS = ("width", "height", "depth")


def load(d):
    """Return ({id: entry}, Path) for an output dir; entries synthesized from *.svg if no index."""
    if d is None:
        return None
    p = Path(d)
    if not p.is_dir():
        sys.exit(f"make-report: not a directory: {d}")
    entries = {}
    idx = p / "index.json"
    if idx.exists():
        for e in json.loads(idx.read_text(encoding="utf-8")):
            entries[e["id"]] = e
    for svg in p.glob("*.svg"):
        entries.setdefault(svg.stem, {"id": svg.stem})
    return entries, p


def id_key(i):
    m = re.match(r"(.*)-(\d+)$", i)
    return (m.group(1), int(m.group(2))) if m else (i, 0)


def fmt(x):
    return "" if x is None else f"{x:.3f}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ours", required=True)
    ap.add_argument("--ref", required=True, help="first reference (e.g. out/mathjax)")
    ap.add_argument("--ref2", help="second reference (e.g. out/lualatex)")
    ap.add_argument("--out", required=True, help="report HTML path")
    ap.add_argument("--tol", type=float, default=0.05, help="highlight |delta| above this many em")
    a = ap.parse_args()

    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    cols = [("ours", load(a.ours)), (Path(a.ref).name or "ref", load(a.ref))]
    if a.ref2:
        cols.append((Path(a.ref2).name or "ref2", load(a.ref2)))

    ids = set()
    for _, (ents, _) in cols:
        ids |= set(ents)
    ids = sorted(ids, key=id_key)

    def info(i):
        for _, (ents, _) in reversed(cols):  # prefer reference metadata (has tex/file)
            e = ents.get(i)
            if e and "tex" in e:
                return e
        return {"id": i}

    files = sorted({(info(i).get("file") or id_key(i)[0] + ".txt") for i in ids})
    rows = []
    n_over = 0
    for i in ids:
        meta = info(i)
        f = meta.get("file") or id_key(i)[0] + ".txt"
        cells = []
        ours_e = cols[0][1][0].get(i)
        for name, (ents, d) in cols:
            e = ents.get(i)
            svg = d / f"{i}.svg"
            if e is None and not svg.exists():
                cells.append('<td class="img missing">missing</td>')
                continue
            parts = []
            if svg.exists():
                rel = os.path.relpath(svg.resolve(), out.parent.resolve())
                parts.append(f'<img loading="lazy" src="{html.escape(rel)}" alt="{name}">')
            else:
                parts.append('<span class="missing">missing svg</span>')
            if e is not None:
                if e.get("ok") is False:
                    parts.append(f'<div class="err">{html.escape(str(e.get("error") or "error"))}</div>')
                m = " ".join(f"{k[0]}={fmt(e.get(k))}" for k in METRICS if e.get(k) is not None)
                if m:
                    parts.append(f'<div class="m">{m}</div>')
            cells.append(f'<td class="img">{"".join(parts)}</td>')
        over_row = False
        for name, (ents, _) in cols[1:]:
            r = ents.get(i)
            ds = []
            for k in METRICS:
                ov = ours_e.get(k) if ours_e else None
                rv = r.get(k) if r else None
                if ov is None or rv is None:
                    ds.append('<span class="na">–</span>')
                    continue
                dlt = ov - rv
                bad = abs(dlt) > a.tol
                over_row |= bad
                ds.append(f'<span class="{"bad" if bad else "good"}">{k[0]} {dlt:+.3f}</span>')
            cells.append(f'<td class="d">{"<br>".join(ds)}</td>')
        n_over += over_row
        mode = "display" if meta.get("display", True) else "inline"
        tex = html.escape(meta.get("tex", ""))
        rows.append(
            f'<tr data-file="{html.escape(f)}" data-over="{int(over_row)}">'
            f'<td class="id">{html.escape(i)}<div class="mode">{mode}</div></td>'
            f'<td class="tex"><code>{tex}</code></td>{"".join(cells)}</tr>')

    head = "".join(f"<th>{html.escape(n)}</th>" for n, _ in cols)
    head += "".join(f"<th>Δ ours−{html.escape(n)} (em)</th>" for n, _ in cols[1:])
    opts = "".join(f'<option value="{html.escape(f)}">{html.escape(f)}</option>' for f in files)
    page = f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>mathset oracle report</title>
<style>
body{{font:14px system-ui,sans-serif;margin:16px;background:#fff;color:#111}}
table{{border-collapse:collapse;width:100%}}
td,th{{border:1px solid #ccc;padding:4px 6px;vertical-align:top}}
th{{background:#f3f3f3;position:sticky;top:0}}
td.img img{{max-width:420px;max-height:200px;font-size:24px}}
td.tex code{{white-space:pre-wrap;word-break:break-all;font-size:12px}}
td.tex{{max-width:320px}}
.id{{white-space:nowrap;font-family:monospace}} .mode{{color:#888;font-size:11px}}
.m{{color:#555;font-size:11px;font-family:monospace}}
.err{{color:#b00;font-size:11px;max-width:300px}}
.missing{{color:#b00;font-style:italic}}
.d{{font-family:monospace;font-size:12px;white-space:nowrap}}
.bad{{background:#fdd;color:#900;font-weight:bold}} .good{{color:#070}} .na{{color:#aaa}}
#bar{{margin-bottom:10px;display:flex;gap:16px;flex-wrap:wrap;align-items:center}}
</style></head><body>
<h1>mathset oracle report</h1>
<div id="bar">
<label>File: <select id="file"><option value="">(all)</option>{opts}</select></label>
<label><input type="checkbox" id="over"> only rows over tolerance ({a.tol} em)</label>
<span id="count"></span>
</div>
<p>ours = <code>{html.escape(a.ours)}</code>; references: {", ".join(f"<code>{html.escape(n)}</code>" for n, _ in cols[1:])}.
{len(ids)} ids, {n_over} with a metric delta over tolerance.</p>
<table><thead><tr><th>id</th><th>TeX</th>{head}</tr></thead><tbody>
{chr(10).join(rows)}
</tbody></table>
<script>
const sel=document.getElementById('file'),ov=document.getElementById('over'),cnt=document.getElementById('count');
function upd(){{let n=0;for(const r of document.querySelectorAll('tbody tr')){{
const show=(!sel.value||r.dataset.file===sel.value)&&(!ov.checked||r.dataset.over==='1');
r.style.display=show?'':'none';n+=show;}}cnt.textContent=n+' rows shown';}}
sel.onchange=upd;ov.onchange=upd;upd();
</script>
</body></html>
"""
    out.write_text(page, encoding="utf-8")
    print(f"wrote {out}: {len(ids)} rows, {n_over} over tolerance {a.tol} em", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
