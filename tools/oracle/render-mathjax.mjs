#!/usr/bin/env node
// MathJax reference oracle for the mathset corpus.
//
// Corpus mode:
//   node render-mathjax.mjs --corpus ../../tests/corpus --out out/mathjax [--filter scripts] [--png]
//                           [--timeout 10000] [--jobs N] [--no-shims] [--include-excluded]
// Single-formula mode (SVG on stdout, metrics JSON on stderr):
//   node render-mathjax.mjs --tex '\frac{a}{b}' [--inline] [--no-shims] > out.svg
//
// Every formula is rendered with a *fresh* MathJax document (so \newcommand/\def/\label
// state never leaks between formulas) inside a pool of forked child processes, one formula
// at a time per child. Each job has a wall-clock timeout and each child has its own V8 heap
// cap (--max-old-space-size); a child that hangs or dies (OOM, crash) is SIGKILLed, the
// formula is recorded as an error, and a fresh child is forked. Children are also recycled
// every RECYCLE jobs so slow leaks cannot accumulate.
// The corpus files in EXCLUDED (designed to explode) are skipped unless --include-excluded.
// See README.md for the exact metric derivation.

import {fork} from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {fileURLToPath} from 'node:url';

const SELF = fileURLToPath(import.meta.url);
const IS_CHILD = process.env.OT_MATHJAX_CHILD === '1';

// Corpus files never fed to MathJax by default: they contain inputs designed to exhaust
// resources (a previous run of MathJax on adversarial.txt reached 26 GB RSS).
export const EXCLUDED = ['adversarial', 'errors'];
const CHILD_HEAP_MB = 768;  // per-child V8 old-space cap
const RECYCLE = 200;        // fork a fresh child after this many formulas

// MathJax's TeX x-height (MathJax TeX font params.x_height); SVG output expresses
// width/height/vertical-align in ex using this factor: ex = em / X_HEIGHT.
export const X_HEIGHT = 0.442;

// Macros MathJax 3 lacks but that the corpus uses. They are approximations and every
// formula that uses one is marked with `shims: [...]` in index.json.
const SHIMS = {
  bm: ['\\boldsymbol{#1}', 1],       // bm.sty ~ \boldsymbol
  mathbbm: ['\\mathbb{#1}', 1],      // bbm.sty glyphs differ; \mathbb is the nearest MathJax has
  vcentcolon: '\\mathrel{\\vcenter{:}}', // mathtools \vcentcolon (missing from MathJax 3.2 mathtools)
};

// ---------------------------------------------------------------------------------------
// Rendering (used by workers and by single-formula mode)
// ---------------------------------------------------------------------------------------
async function makeRenderer({shims = true} = {}) {
  const {mathjax} = await import('mathjax-full/js/mathjax.js');
  const {TeX} = await import('mathjax-full/js/input/tex.js');
  const {SVG} = await import('mathjax-full/js/output/svg.js');
  const {liteAdaptor} = await import('mathjax-full/js/adaptors/liteAdaptor.js');
  const {RegisterHTMLHandler} = await import('mathjax-full/js/handlers/html.js');
  const {AllPackages} = await import('mathjax-full/js/input/tex/AllPackages.js');
  const adaptor = liteAdaptor();
  RegisterHTMLHandler(adaptor);
  // All packages except noerrors (errors must surface) and noundefined (undefined macros
  // must be errors, not red text).
  const packages = AllPackages.filter((p) => p !== 'noerrors' && p !== 'noundefined');
  const macros = shims ? SHIMS : {};

  return function render(tex, display) {
    const errors = [];
    const doc = mathjax.document('', {
      InputJax: new TeX({
        packages,
        tags: 'ams',
        macros,
        formatError(jax, err) {
          errors.push(err.message);
          return jax.formatError(err);
        },
      }),
      OutputJax: new SVG({fontCache: 'none'}),
    });
    const node = doc.convert(tex, {display});
    const svgNode = adaptor.firstChild(node);
    let svg = adaptor.outerHTML(svgNode);
    if (!errors.length && svg.includes('data-mml-node="merror"')) {
      const m = svg.match(/data-mjx-error="([^"]*)"/);
      errors.push(m ? m[1] : 'merror in output');
    }
    // Standalone file must be well-formed XML: liteAdaptor leaves bare '&' in attributes
    // (e.g. data-mjx-error="Misplaced &") and passes through XML-illegal control chars.
    svg = svg.replace(/&(?!(?:amp|lt|gt|quot|apos|#\d+|#x[0-9a-fA-F]+);)/g, '&amp;')
             .replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F￾￿]/g, '');
    // Add XML namespaces that are implicit when embedded in HTML.
    if (!svg.includes('xmlns:xlink')) {
      svg = svg.replace('<svg ', '<svg xmlns:xlink="http://www.w3.org/1999/xlink" ');
    }
    const used = shims ? Object.keys(SHIMS).filter((k) => new RegExp('\\\\' + k + '(?![a-zA-Z])').test(tex)) : [];
    return {svg, error: errors.length ? errors.join('; ') : null, metrics: metricsFromSvg(svg), shims: used};
  };
}

const r3 = (x) => (x == null || Number.isNaN(x) ? null : Math.round(x * 1000) / 1000);

export function metricsFromSvg(svg) {
  const open = svg.slice(0, svg.indexOf('>') + 1);
  const attr = (n) => {
    const m = open.match(new RegExp(`\\s${n}="([^"]*)"`));
    return m ? m[1] : null;
  };
  const style = attr('style') || '';
  const va = style.match(/vertical-align:\s*(-?[\d.]+)ex/);
  const minw = style.match(/min-width:\s*(-?[\d.]+)ex/);
  const valign_ex = va ? parseFloat(va[1]) : 0;
  const wAttr = attr('width') || '';
  const hAttr = attr('height') || '';
  const width_ex = wAttr.endsWith('ex') ? parseFloat(wAttr) : minw ? parseFloat(minw[1]) : null;
  const height_ex = hAttr.endsWith('ex') ? parseFloat(hAttr) : null;
  const vb = attr('viewBox');
  let width, height, depth, source;
  if (vb) {
    // viewBox = "minX minY W H" in 1/1000 em; baseline is y=0; minY = -ascent.
    const [, minY, W, H] = vb.trim().split(/\s+/).map(Number);
    width = W / 1000;
    height = -minY / 1000;
    depth = (H + minY) / 1000;
    source = 'viewBox';
  } else {
    // Tagged display equations: MathJax emits width="100%" without a viewBox. Fall back
    // to the ex attributes (rounded to 0.001ex by MathJax).
    width = width_ex != null ? width_ex * X_HEIGHT : null;
    depth = -valign_ex * X_HEIGHT;
    height = height_ex != null ? height_ex * X_HEIGHT - depth : null;
    source = 'ex-attrs';
  }
  return {
    width_ex: r3(width_ex), height_ex: r3(height_ex), valign_ex: r3(valign_ex),
    width: r3(width), height: r3(height), depth: r3(depth), metric_source: source,
  };
}

// ---------------------------------------------------------------------------------------
// PNG rasterisation via @resvg/resvg-js (prebuilt native binary, no system deps).
// ---------------------------------------------------------------------------------------
async function makeRasterizer(pxPerEm = 40) {
  const {Resvg} = await import('@resvg/resvg-js');
  return function toPng(svg, m) {
    // resvg does not understand ex units / width="100%": rewrite the outer size in px.
    let s = svg;
    if (m.width != null && m.height != null) {
      const w = Math.max(1, Math.ceil(m.width * pxPerEm));
      const h = Math.max(1, Math.ceil((m.height + m.depth) * pxPerEm));
      // Huge pixmaps (e.g. \rule{100000pt}{...}) make resvg abort the whole process.
      if (w > 16384 || h > 16384 || w * h > 64e6) throw new Error(`PNG skipped: ${w}x${h}px too large`);
      s = s.replace(/^<svg([^>]*?)\swidth="[^"]*"/, `<svg$1 width="${w}px"`)
           .replace(/^<svg([^>]*?)\sheight="[^"]*"/, `<svg$1 height="${h}px"`);
    }
    s = s.replace(/currentColor/g, '#000');
    // Glyphs are paths, except characters missing from MathJax's fonts (CJK etc.), which
    // are emitted as <text font-family="serif">: only then load system fonts (slow).
    const text = s.includes('<text');
    const r = new Resvg(s, {background: '#ffffff',
      font: {loadSystemFonts: text, serifFamily: 'Noto Serif CJK SC', defaultFontFamily: 'Noto Serif CJK SC'}});
    return r.render().asPng();
  };
}

// ---------------------------------------------------------------------------------------
// Worker
// ---------------------------------------------------------------------------------------
if (IS_CHILD) {
  const workerData = JSON.parse(process.env.OT_MATHJAX_CFG);
  const render = await makeRenderer({shims: workerData.shims});
  const toPng = workerData.png ? await makeRasterizer() : null;
  process.on('disconnect', () => process.exit(0));
  process.on('message', (job) => {
    let res;
    try {
      const r = render(job.tex, job.display);
      fs.writeFileSync(path.join(workerData.out, job.id + '.svg'), r.svg);
      let png_error = null;
      if (toPng) {
        try { fs.writeFileSync(path.join(workerData.out, job.id + '.png'), toPng(r.svg, r.metrics)); }
        catch (e) { png_error = String(e && e.message || e); }
      }
      res = {ok: !r.error, error: r.error, ...r.metrics, shims: r.shims, png_error};
    } catch (e) {
      res = {ok: false, error: 'exception: ' + String(e && e.message || e)};
    }
    process.send({key: job.key, res});
  });
  process.send({ready: true});
}

// ---------------------------------------------------------------------------------------
// Corpus parsing (format documented in tests/corpus/README or tools/oracle/README.md)
// ---------------------------------------------------------------------------------------
export function parseCorpus(dir, filter, includeExcluded = false) {
  const files = fs.readdirSync(dir).filter((f) => f.endsWith('.txt')).sort();
  const out = [];
  for (const f of files) {
    const stem = f.slice(0, -4);
    if (!includeExcluded && EXCLUDED.includes(stem)) {
      process.stderr.write(`skipping excluded corpus file ${f} (use --include-excluded to force)\n`);
      continue;
    }
    if (filter && !filter.some((x) => stem === x || stem.includes(x))) continue;
    const lines = fs.readFileSync(path.join(dir, f), 'utf8').split(/\r?\n/);
    let n = 0;
    lines.forEach((raw, i) => {
      if (raw.trim() === '' || raw.startsWith('#')) return;
      let tex = raw, display = true;
      if (raw.startsWith('@inline ')) { tex = raw.slice(8); display = false; }
      n += 1;
      out.push({id: `${stem}-${String(n).padStart(3, '0')}`, file: f, line: i + 1, tex, display});
    });
  }
  return out;
}

function parseArgs(argv) {
  const a = {filter: null, png: false, inline: false, shims: true, timeout: 10000, includeExcluded: false,
             jobs: Math.max(1, Math.min(4, os.availableParallelism ? os.availableParallelism() : os.cpus().length))};
  for (let i = 0; i < argv.length; i++) {
    const k = argv[i];
    const next = () => argv[++i];
    if (k === '--corpus') a.corpus = next();
    else if (k === '--out') a.out = next();
    else if (k === '--filter') a.filter = next().split(',');
    else if (k === '--png') a.png = true;
    else if (k === '--tex') a.tex = next();
    else if (k === '--inline') a.inline = true;
    else if (k === '--no-shims') a.shims = false;
    else if (k === '--timeout') a.timeout = parseInt(next(), 10);
    else if (k === '--jobs') a.jobs = Math.max(1, Math.min(8, parseInt(next(), 10)));
    else if (k === '--include-excluded') a.includeExcluded = true;
    else if (k === '-h' || k === '--help') a.help = true;
    else { console.error('unknown argument: ' + k); process.exit(2); }
  }
  return a;
}

async function runCorpus(args) {
  const items = parseCorpus(args.corpus, args.filter, args.includeExcluded);
  fs.mkdirSync(args.out, {recursive: true});
  const out = path.resolve(args.out);
  const results = new Array(items.length);
  let next = 0, done = 0;
  const t0 = Date.now();

  await new Promise((resolveAll) => {
    const cfg = JSON.stringify({out, png: args.png, shims: args.shims});
    const spawn = () => {
      const w = fork(SELF, [], {
        env: {...process.env, OT_MATHJAX_CHILD: '1', OT_MATHJAX_CFG: cfg},
        execArgv: [`--max-old-space-size=${CHILD_HEAP_MB}`],
        stdio: ['ignore', 'ignore', 'inherit', 'ipc'],
      });
      const st = {w, job: null, timer: null, dead: false, count: 0};
      const kill = () => { st.dead = true; clearTimeout(st.timer); try { w.kill('SIGKILL'); } catch {} };
      const finish = (res) => {
        clearTimeout(st.timer);
        const it = items[st.job];
        results[st.job] = {...it, ...res};
        st.job = null;
        done += 1;
        if (done % 100 === 0) process.stderr.write(`  ${done}/${items.length}\n`);
        if (done === items.length) resolveAll();
      };
      const feed = () => {
        if (next >= items.length) { kill(); return; }
        if (st.count >= RECYCLE) { kill(); spawn(); return; }
        st.job = next++;
        st.count += 1;
        const it = items[st.job];
        st.timer = setTimeout(() => {
          // Hung (MathJax conversion is synchronous): kill the child, record, respawn.
          kill();
          finish({ok: false, error: `timeout after ${args.timeout} ms`});
          spawn();
        }, args.timeout);
        w.send({key: st.job, id: it.id, tex: it.tex, display: it.display});
      };
      w.on('message', (m) => {
        if (st.dead) return;
        if (m.ready) return feed();
        if (m.key !== st.job) return;
        finish(m.res);
        feed();
      });
      const died = (why) => {
        if (st.dead) return;
        kill();
        if (st.job != null) finish({ok: false, error: why});
        if (next < items.length) spawn();
      };
      w.on('error', (e) => died('worker crashed: ' + String(e && e.message || e)));
      w.on('exit', (code, sig) => died(`worker died (exit ${code}, signal ${sig}), likely out of memory`));
    };
    if (!items.length) return resolveAll();
    for (let i = 0; i < Math.min(args.jobs, items.length); i++) spawn();
  });

  const keys = ['id', 'file', 'line', 'tex', 'display', 'ok', 'error', 'width_ex', 'height_ex', 'valign_ex',
                'width', 'height', 'depth', 'metric_source', 'shims', 'png_error'];
  const index = results.map((r) => Object.fromEntries(keys.filter((k) => k in r).map((k) => [k, r[k]])));
  const idxPath = path.join(out, 'index.json');
  let full = index;
  if (args.filter && fs.existsSync(idxPath)) {
    // Partial run: merge into the existing index instead of truncating it.
    const merged = new Map(JSON.parse(fs.readFileSync(idxPath, 'utf8')).map((r) => [r.id, r]));
    for (const r of index) merged.set(r.id, r);
    full = [...merged.values()].sort((x, y) => (x.file < y.file ? -1 : x.file > y.file ? 1 : x.line - y.line));
  }
  fs.writeFileSync(idxPath, JSON.stringify(full, null, 1) + '\n');
  const ok = index.filter((r) => r.ok).length;
  const secs = ((Date.now() - t0) / 1000).toFixed(1);
  console.error(`rendered ${index.length} formulas: ${ok} ok, ${index.length - ok} error, in ${secs}s -> ${out}`);
  const byFile = {};
  for (const r of index) {
    const s = (byFile[r.file] ||= {ok: 0, err: 0});
    r.ok ? s.ok++ : s.err++;
  }
  for (const [f, s] of Object.entries(byFile)) console.error(`  ${f.padEnd(22)} ok ${String(s.ok).padStart(4)}  err ${String(s.err).padStart(4)}`);
}

if (!IS_CHILD) {
  process.stderr.on('error', () => {}); // e.g. EPIPE when piped into `head`
  const args = parseArgs(process.argv.slice(2));
  if (args.help || (!args.tex && !(args.corpus && args.out))) {
    console.error('usage: render-mathjax.mjs --corpus DIR --out DIR [--filter a,b] [--png] [--timeout MS] [--jobs N] [--no-shims]\n' +
                  '       render-mathjax.mjs --tex TEX [--inline] [--no-shims] > out.svg');
    process.exit(args.help ? 0 : 2);
  }
  if (args.tex != null) {
    const render = await makeRenderer({shims: args.shims});
    const r = render(args.tex, !args.inline);
    process.stdout.write(r.svg + '\n');
    process.stderr.write(JSON.stringify({ok: !r.error, error: r.error, ...r.metrics, shims: r.shims}) + '\n');
    process.exitCode = r.error ? 1 : 0;
  } else {
    await runCorpus(args);
  }
}
