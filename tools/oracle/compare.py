#!/usr/bin/env python3
"""Compare box metrics of our renderer against an oracle.

usage: compare.py OURS_DIR REF_DIR [--tol 0.05] [--worst 20] [--file STEM]

Both directories contain index.json files (same shape as the oracles').
Prints per-corpus-file agreement and the worst formulas by max |delta|.
"""
import argparse
import json
import os
from collections import defaultdict


def load(d):
    with open(os.path.join(d, 'index.json'), encoding='utf-8') as f:
        return {e['id']: e for e in json.load(f)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('ours')
    ap.add_argument('ref')
    ap.add_argument('--tol', type=float, default=0.05)
    ap.add_argument('--worst', type=int, default=20)
    ap.add_argument('--file')
    a = ap.parse_args()
    ours, ref = load(a.ours), load(a.ref)
    per_file = defaultdict(lambda: [0, 0])
    rows = []
    for id_, r in ref.items():
        o = ours.get(id_)
        if not o or not r.get('ok') or r.get('width') is None:
            continue
        if a.file and not id_.startswith(a.file + '-'):
            continue
        d = [o[k] - r[k] for k in ('width', 'height', 'depth')]
        worst = max(abs(x) for x in d)
        f = r['file']
        per_file[f][1] += 1
        if worst <= a.tol:
            per_file[f][0] += 1
        rows.append((worst, id_, d, r['tex']))
    total_ok = sum(v[0] for v in per_file.values())
    total = sum(v[1] for v in per_file.values())
    print(f'within {a.tol}em: {total_ok}/{total}')
    for f in sorted(per_file):
        ok, n = per_file[f]
        print(f'  {f:20s} {ok:4d}/{n:<4d}')
    rows.sort(reverse=True)
    print('\nworst:')
    for worst, id_, d, tex in rows[:a.worst]:
        print(f'  {id_:18s} dw={d[0]:+.3f} dh={d[1]:+.3f} dd={d[2]:+.3f}  {tex[:70]}')


if __name__ == '__main__':
    main()
