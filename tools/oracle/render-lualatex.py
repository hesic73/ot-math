#!/usr/bin/env python3
"""LuaLaTeX reference oracle for the mathset corpus (python3, stdlib only).

Corpus mode:
    python3 render-lualatex.py --corpus ../../tests/corpus --out out/lualatex
                               [--filter scripts,fractions] [--jobs N<=4] [--timeout 15] [--keep]
                               [--include-excluded]
Single formula (writes <out>/single.svg, prints the index entry as JSON):
    python3 render-lualatex.py --tex '\\frac{a}{b}' [--inline] [--out out/lualatex-single]

Each formula is compiled in its own lualatex run (unicode-math + Latin Modern Math, 10pt),
in parallel, with a per-formula wall-clock timeout. The formula is boxed, its \\wd/\\ht/\\dp are
written to the log, and the box is shipped out on a tightly-cropped standalone page which
dvisvgm converts to SVG with glyphs as paths (--no-fonts). See README.md for details.

Corpus files listed in EXCLUDED (inputs designed to exhaust resources) are skipped unless
--include-excluded is given. Run the whole thing under a memory cap (see README.md).
"""

import argparse
import concurrent.futures as cf
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

MATH_FONT = "latinmodern-math.otf"
EXCLUDED = ("adversarial", "errors")
MAX_JOBS = 4
CJK_FALLBACK = "Noto Serif CJK SC"  # covers Han, kana and Hangul; used only via luaotfload fallback

PREAMBLE = r"""\documentclass[10pt,border=%(border)s]{standalone}
\usepackage{amsmath,amscd,mathtools,extpfeil,arydshln}
\usepackage{xcolor,cancel,braket,bbm}
\usepackage[version=4]{mhchem}
\usepackage{unicode-math}
\setmathfont{%(mathfont)s}
%% Compatibility shims (unicode-math breaks \boldsymbol/\bm and lacks some amssymb/latexsym
%% names). They are approximations and are reported per formula as "shims" in index.json.
\AtBeginDocument{%%
  \def\boldsymbol#1{\symbfit{#1}}\def\bm#1{\symbfit{#1}}%%
  \def\square{\mdlgwhtsquare}\def\blacksquare{\mdlgblksquare}\def\Box{\mdlgwhtsquare}%%
  \def\Diamond{\mdlgwhtdiamond}\def\lozenge{\mdlgwhtlozenge}\def\blacklozenge{\mdlgblklozenge}%%
  \def\circlearrowleft{\acwopencirclearrow}\def\circlearrowright{\cwopencirclearrow}%%
  \def\lhd{\vartriangleleft}\def\rhd{\vartriangleright}%%
  \def\unlhd{\trianglelefteq}\def\unrhd{\trianglerighteq}\def\leadsto{\rightsquigarrow}%%
  \def\thicksim{\sim}\def\thickapprox{\approx}\def\degree{{}^{\circ}}%%
  \def\circledR{\mathord{\text{\textregistered}}}\def\circledS{\mathord{\text{\textcircled{\scriptsize S}}}}%%
  \def\yen{\mathord{\text{\textyen}}}}
%% MathJax allows \DeclareMathOperator anywhere; LaTeX makes it preamble-only. An equivalent
%% that build_document() swaps in inside the formula when it is used.
\NewDocumentCommand\OTDeclareMathOperator{smm}{\IfBooleanTF{#1}%%
  {\newcommand#2{\operatorname*{#3}}}{\newcommand#2{\operatorname{#3}}}}
\directlua{luaotfload.add_fallback("otcjk",{"%(cjk)s:mode=harf;"})}
\setmainfont{Latin Modern Roman}[RawFeature={fallback=otcjk}]
\makeatletter
\newcommand\OT@zeroskips{\abovedisplayskip=0pt \belowdisplayskip=0pt
  \abovedisplayshortskip=0pt \belowdisplayshortskip=0pt \parskip=0pt \parindent=0pt
  \jot=3pt}
%% Horizontal ink extent of a box: walk it recursively, tracking x positions (using the
%% effective, i.e. stretched/shrunk, glue of each parent), and record the min/max x covered by
%% glyphs and rules. Used for display environments, whose lines are \hsize wide.
\directlua{
  local HL, VL, GL, KN, RL, GY, MA = node.id("hlist"), node.id("vlist"), node.id("glue"),
    node.id("kern"), node.id("rule"), node.id("glyph"), node.id("math")
  local lo, hi
  local function mark(a, b)
    if a > b then a, b = b, a end
    if not lo or a < lo then lo = a end
    if not hi or b > hi then hi = b end
  end
  local walkbox
  local function walk(parent, x)
    local horiz = parent.id == HL
    for n in node.traverse(parent.head) do
      if horiz then
        if n.id == HL or n.id == VL then walkbox(n, x); x = x + n.width
        elseif n.id == GY then mark(x, x + n.width); x = x + n.width
        elseif n.id == RL then if n.width > 0 then mark(x, x + n.width) end; x = x + n.width
        elseif n.id == KN then x = x + n.kern
        elseif n.id == GL then x = x + node.effective_glue(n, parent)
        elseif n.id == MA then x = x + (n.surround or 0) end
      else
        if n.id == HL or n.id == VL then walkbox(n, x + n.shift)
        elseif n.id == RL and n.width > -1073741824 then mark(x, x + n.width) end
      end
    end
  end
  walkbox = function(b, x) if b.head then walk(b, x) end end
  function ot_inkextent(boxnum)
    lo, hi = nil, nil
    local b = tex.box[boxnum]
    if b then walkbox(b, 0) end
    tex.setdimen("global", "OTinklo", lo or 0)
    tex.setdimen("global", "OTinkwd", (hi or 0) - (lo or 0))
  end
}
\newdimen\OTinklo \newdimen\OTinkwd
\newcommand\OT@report{%%
  \immediate\write-1{OTDIM wd=\the\wd0 \space ht=\the\ht0 \space dp=\the\dp0 \space
    quad=\the\fontdimen6\textfont2 \space xheight=\the\fontdimen5\textfont2 \space}}
\makeatother
"""

INLINE_BODY = r"""\begin{document}
\makeatletter
\setbox0\hbox{%(open)s%(tex)s%(close)s}%%
\OT@report
\copy0
\makeatother
\end{document}
"""

# Display environments that cannot live inside $...$ : typeset as a paragraph instead. The
# width is the horizontal ink extent (lines are \hsize wide); the vbox (whose \ht+\dp is the
# total height LaTeX allots, including row struts) is \vcenter'ed on the math axis so that
# height/depth follow the same convention as `aligned` and as MathJax's tables.
DISPLAY_BODY = r"""\begin{document}
\makeatletter
\setbox2\vbox{\hsize=345pt \linewidth=\hsize \OT@zeroskips \noindent
%(tex)s
\par}%%
\directlua{ot_inkextent(2)}%%
\setbox0\hbox to \OTinkwd{\kern-\OTinklo $\vcenter{\copy2}$\hss}%% centered on the math axis, like aligned
\OT@report
\copy0
\makeatother
\end{document}
"""

DISPLAY_ENVS = ("align", "gather", "multline", "equation", "flalign", "alignat", "eqnarray")
RE_TOP_ENV = re.compile(r"\\begin\{(?:%s)\*?\}" % "|".join(DISPLAY_ENVS))
# Equation numbers/tags make the measured line width meaningless (tag is flushed right in a
# 345pt line): for these the SVG is still produced but width/height/depth are null.
RE_TAGGED = re.compile(r"\\tag(?![A-Za-z])|\\begin\{(?:%s)\}" % "|".join(DISPLAY_ENVS))
RE_NEEDS_DISPLAY = re.compile(r"\\(?:tag|label|notag|nonumber)(?![A-Za-z])|\\begin\{split\}")


def parse_corpus(directory, filters=None, include_excluded=False):
    items = []
    for f in sorted(Path(directory).glob("*.txt")):
        stem = f.stem
        if stem in EXCLUDED and not include_excluded:
            print(f"skipping excluded corpus file {f.name} (use --include-excluded to force)", file=sys.stderr)
            continue
        if filters and not any(stem == x or x in stem for x in filters):
            continue
        n = 0
        for i, raw in enumerate(f.read_text(encoding="utf-8").splitlines(), start=1):
            if raw.strip() == "" or raw.startswith("#"):
                continue
            tex, display = raw, True
            if raw.startswith("@inline "):
                tex, display = raw[len("@inline "):], False
            n += 1
            items.append({"id": f"{stem}-{n:03d}", "file": f.name, "line": i, "tex": tex, "display": display})
    return items


# MathJax starts every formula with fresh macro state, so `\newcommand{\set}` in a formula is
# legal there even though braket.sty already defines \set. Mirror that: names that the formula
# itself \newcommand's are \let to \relax first (LaTeX treats \relax as "not defined").
RE_NEWCMD = re.compile(r"\\newcommand\*?\s*\{?\s*\\([A-Za-z]+)")


def build_document(tex, display):
    undef = "".join(r"\let\%s\relax " % n for n in dict.fromkeys(RE_NEWCMD.findall(tex)))
    if "DeclareMathOperator" in tex:
        undef = r"\let\DeclareMathOperator\OTDeclareMathOperator " + undef
    tex = undef + tex
    pre = PREAMBLE % {"mathfont": MATH_FONT, "cjk": CJK_FALLBACK, "border": "1pt"}
    if display and (RE_TOP_ENV.search(tex) or RE_NEEDS_DISPLAY.search(tex)):
        # Display lines can have ink above/below the vbox; pad the *page* (not the metrics).
        pre = PREAMBLE % {"mathfont": MATH_FONT, "cjk": CJK_FALLBACK, "border": "3pt"}
        body_tex = tex if RE_TOP_ENV.search(tex) else r"\begin{equation*}" + tex + r"\end{equation*}"
        return pre + DISPLAY_BODY % {"tex": body_tex}, "display-vbox"
    if display:
        return pre + INLINE_BODY % {"open": r"$\displaystyle ", "tex": tex, "close": "$"}, "hbox"
    return pre + INLINE_BODY % {"open": "$", "tex": tex, "close": "$"}, "hbox"


def pt(s):
    return float(s[:-2]) if s and s.endswith("pt") else None


def r3(x):
    return None if x is None else round(x, 3)


def run(cmd, cwd, timeout):
    """Run in its own process group so a timeout kills everything it spawned."""
    p = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         stdin=subprocess.DEVNULL, start_new_session=True)
    try:
        out, _ = p.communicate(timeout=timeout)
        return p.returncode, out.decode("utf-8", "replace"), False
    except subprocess.TimeoutExpired:
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        p.communicate()
        return None, "", True


def first_errors(log, limit=3):
    errs = []
    lines = log.splitlines()
    for i, ln in enumerate(lines):
        if ln.startswith("! "):
            msg = ln[2:].strip()
            # attach the "l.<n> ..." context line if present
            for ctx in lines[i + 1:i + 8]:
                if re.match(r"l\.\d+ ", ctx):
                    msg += " [" + ctx.strip()[:80] + "]"
                    break
            errs.append(msg)
            if len(errs) >= limit:
                break
    return errs


def render_one(item, out_dir, work_root, timeout, keep):
    work = work_root / item["id"]
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    doc, mode = build_document(item["tex"], item["display"])
    (work / "f.tex").write_text(doc, encoding="utf-8")
    res = {"ok": False, "error": None, "metric_source": mode,
           "shims": sorted(set(RE_SHIM.findall(item["tex"])))}
    if "DeclareMathOperator" in item["tex"]:
        res["shims"].append("DeclareMathOperator-in-body")
    t0 = time.time()
    rc, _, timed_out = run(["lualatex", "-interaction=nonstopmode", "-file-line-error=no", "f.tex"], work, timeout)
    res["seconds"] = round(time.time() - t0, 2)
    log = ""
    if (work / "f.log").exists():
        log = (work / "f.log").read_text(encoding="utf-8", errors="replace")
    errs = first_errors(log)
    m = re.search(r"OTDIM wd=(\S+) ht=(\S+) dp=(\S+) quad=(\S+) xheight=(\S+)", log)
    if timed_out:
        errs.insert(0, f"timeout after {timeout}s")
    elif not m and not errs:
        errs.append(f"no measurement produced (lualatex exit {rc})")
    tagged = item["display"] and RE_TAGGED.search(item["tex"]) is not None
    if tagged:
        res["metric_source"] = "tagged (metrics null)"
    if m and not tagged:
        wd, ht, dp, quad, xh = (pt(g) for g in m.groups())
        quad = quad or 10.0
        xh = xh or 4.3
        res.update({
            "width": r3(wd / quad), "height": r3(ht / quad), "depth": r3(dp / quad),
            "width_ex": r3(wd / xh), "height_ex": r3((ht + dp) / xh), "valign_ex": r3(-dp / xh),
            "width_pt": wd, "height_pt": ht, "depth_pt": dp, "em_pt": quad, "ex_pt": xh,
        })
    pdf = work / "f.pdf"
    if pdf.exists() and not timed_out:
        rc2, out2, to2 = run(["dvisvgm", "--pdf", "--no-fonts", "-o", "f.svg", "f.pdf"], work, timeout)
        if (work / "f.svg").exists():
            shutil.copyfile(work / "f.svg", out_dir / (item["id"] + ".svg"))
        else:
            res["svg_error"] = "dvisvgm failed" + (" (timeout)" if to2 else "") + ": " + out2.strip()[-200:]
    res["ok"] = not errs and m is not None
    res["error"] = "; ".join(errs) if errs else None
    if keep or not res["ok"]:
        (out_dir / "logs").mkdir(exist_ok=True)
        if log:
            (out_dir / "logs" / (item["id"] + ".log")).write_text(log, encoding="utf-8")
        (out_dir / "logs" / (item["id"] + ".tex")).write_text(doc, encoding="utf-8")
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
    return res


SHIMMED = ["boldsymbol", "bm", "square", "blacksquare", "Box", "Diamond", "lozenge", "blacklozenge",
           "circlearrowleft", "circlearrowright", "lhd", "rhd", "unlhd", "unrhd", "leadsto", "thicksim",
           "thickapprox", "degree", "circledR", "circledS", "yen"]
RE_SHIM = re.compile(r"\\(%s)(?![A-Za-z])" % "|".join(SHIMMED))


KEYS = ["id", "file", "line", "tex", "display", "ok", "error", "width_ex", "height_ex", "valign_ex",
        "width", "height", "depth", "metric_source", "shims", "width_pt", "height_pt", "depth_pt", "em_pt", "ex_pt",
        "seconds", "svg_error"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--corpus")
    ap.add_argument("--out", default=None)
    ap.add_argument("--filter")
    ap.add_argument("--tex")
    ap.add_argument("--inline", action="store_true")
    ap.add_argument("--jobs", type=int, default=MAX_JOBS, help=f"parallel lualatex runs (max {MAX_JOBS})")
    ap.add_argument("--timeout", type=float, default=15.0, help="wall-clock seconds per lualatex/dvisvgm run")
    ap.add_argument("--include-excluded", action="store_true",
                    help="also render %s (dangerous: designed to exhaust resources)" % ", ".join(EXCLUDED))
    ap.add_argument("--keep", action="store_true", help="keep per-formula work dirs and logs")
    a = ap.parse_args()

    for tool in ("lualatex", "dvisvgm"):
        if not shutil.which(tool):
            sys.exit(f"render-lualatex: '{tool}' not found on PATH (install texlive-luatex + dvisvgm)")

    if a.tex is not None:
        items = [{"id": "single", "file": "-", "line": 0, "tex": a.tex, "display": not a.inline}]
        out = Path(a.out or "out/lualatex-single")
    elif a.corpus and a.out:
        items = parse_corpus(a.corpus, a.filter.split(",") if a.filter else None, a.include_excluded)
        out = Path(a.out)
    else:
        ap.error("need --corpus DIR --out DIR, or --tex TEX")

    out.mkdir(parents=True, exist_ok=True)
    work_root = out / "work"
    work_root.mkdir(exist_ok=True)
    t0 = time.time()
    results = [None] * len(items)
    with cf.ThreadPoolExecutor(max_workers=max(1, min(MAX_JOBS, a.jobs))) as ex:
        futs = {ex.submit(render_one, it, out, work_root, a.timeout, a.keep): k for k, it in enumerate(items)}
        done = 0
        for fut in cf.as_completed(futs):
            k = futs[fut]
            try:
                res = fut.result()
            except Exception as e:  # never let one formula kill the run
                res = {"ok": False, "error": f"oracle exception: {e}"}
            results[k] = {**items[k], **res}
            done += 1
            if done % 50 == 0:
                print(f"  {done}/{len(items)}", file=sys.stderr)
    if not a.keep:
        shutil.rmtree(work_root, ignore_errors=True)

    index = [{k: r[k] for k in KEYS if k in r} for r in results]
    if a.tex is not None:
        print(json.dumps(index[0], ensure_ascii=False))
        print(f"svg: {out / 'single.svg'}", file=sys.stderr)
        return 0 if index[0]["ok"] else 1
    idx_path = out / "index.json"
    if a.filter and idx_path.exists():
        # Partial run: merge into the existing index instead of truncating it.
        merged = {r["id"]: r for r in json.loads(idx_path.read_text(encoding="utf-8"))}
        merged.update({r["id"]: r for r in index})
        full = sorted(merged.values(), key=lambda r: (r.get("file", ""), r.get("line", 0)))
    else:
        full = index
    idx_path.write_text(json.dumps(full, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    ok = sum(1 for r in index if r["ok"])
    print(f"rendered {len(index)} formulas: {ok} ok, {len(index) - ok} error, in {time.time() - t0:.1f}s -> {out}",
          file=sys.stderr)
    by = {}
    for r in index:
        s = by.setdefault(r["file"], [0, 0])
        s[0 if r["ok"] else 1] += 1
    for f, (o, e) in by.items():
        print(f"  {f:22s} ok {o:4d}  err {e:4d}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
