#!/usr/bin/env python3
"""Summarizes a smoke run (test/run-wasm.js over every hack): which hacks
failed to run, logged errors, drew nothing, or stopped changing.

    test/smoke-report.py build/smoke    # reads results.jsonl + frames
"""
import json, os, sys
import numpy as np
from PIL import Image

d = sys.argv[1]
rows = []
for line in open(os.path.join(d, 'results.jsonl')):
    try:
        r = json.loads(line)
    except ValueError:
        continue
    name = r['hack']
    issues = []
    if not r['ok']:
        issues.append('FAIL ' + r.get('error', '')[:120])
    errs = [l for l in r.get('log', []) if not l.startswith('log:')
            and 'GPU stall' not in l]
    if errs:
        issues.append('LOG ' + ' | '.join(e[:140] for e in errs[:3]))
    frames = {}
    for f in (1, 60, 200):
        p = os.path.join(d, f'{name}-{f:04d}.png')
        if os.path.exists(p):
            frames[f] = np.asarray(Image.open(p).convert('RGB'), dtype=np.int16)
    if r['ok'] and 200 in frames:
        a = frames[200]
        if (a.max(axis=(0, 1)) - a.min(axis=(0, 1))).max() < 8:
            issues.append('BLANK at 200')
        if 60 in frames and np.abs(frames[60] - a).max() == 0:
            issues.append('STATIC 60..200')
    rows.append((name, issues))

bad = [(n, i) for n, i in rows if i]
for n, i in bad:
    print(f'{n:22} ' + ' ;; '.join(i))
print(f'\n{len(rows) - len(bad)}/{len(rows)} clean', file=sys.stderr)
