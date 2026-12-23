#!/usr/bin/env python3
"""把「常見的另一種念法」補進詞庫：altreads.py lexicon.tsv data/altreads.txt 輸出.tsv [詞的扣分] [單字的扣分]"""
import sys, os, itertools
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from zhuyin import parse, code
lex, tab, out = sys.argv[1:4]
CW = float(sys.argv[4]) if len(sys.argv) > 4 else 2.0
CS = float(sys.argv[5]) if len(sys.argv) > 5 else 5.0
alt = {}; bias = {}
for l in open(tab, encoding='utf8'):
    l = l.split('#')[0].split()
    if l and l[0] == '!': bias[l[1]] = float(l[2]); continue
    if len(l) < 3: continue
    r = [parse(x) for x in l[1:]]
    if None in r: sys.exit(f'注音有誤：{l}')
    s = alt.setdefault((l[0], code(r[0])), [])
    s += [code(x) for x in r[1:] if code(x) not in s]
rows = [l.rstrip('\n').split('\t') for l in open(lex, encoding='utf8')]
for r in rows:
    b = sum(bias.get(ch, 0) for ch in r[0])
    if b: r[2] = f'{float(r[2]) - b:.4f}'
have = {(w, c) for w, c, _ in rows}; add = []
for w, cs, cost in rows:
    c = [int(x) for x in cs.split()]
    if len(c) != len(w): continue
    opts = [[(k, 0)] + [(a, 1) for a in alt.get((ch, k), [])] for ch, k in zip(w, c)]
    if all(len(o) == 1 for o in opts): continue
    for n, v in enumerate(itertools.product(*opts)):
        if n > 24: break
        k = sum(x[1] for x in v); key = ' '.join(str(x[0]) for x in v)
        if not k or (w, key) in have: continue
        have.add((w, key)); base = float(cost)
        add.append((w, key, base - (CS if len(w) == 1 else CW + 0.7 * (k - 1))))
with open(out, 'w', encoding='utf8') as f:
    for r in rows: f.write('\t'.join(r) + '\n')
    for w, k, c in add: f.write(f'{w}\t{k}\t{c:.4f}\n')
print(f'原有 {len(rows)} 筆，補上 {len(add)} 筆')
