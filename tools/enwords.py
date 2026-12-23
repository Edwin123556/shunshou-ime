#!/usr/bin/env python3
"""英文字典 data/enwords.bin：只用來找「字典裡沒有的字」提醒 AI 多看一眼，不會自己改字。
用法：enwords.py en_US 目錄 en_GB 目錄 frequency_dictionary_en_82_765.txt data/enwords_extra.txt data/enwords.bin
  en_US／en_GB：Hunspell 字典（npm 的 dictionary-en、dictionary-en-gb，內含 index.dic、index.aff）；第三個檔案來自 SymSpell
內容：美式、英式的一般字；只有大寫寫法的專有名詞另外標記（=friday：寫成 Friday 才算對）；SymSpell 補一些常用的長字；加上補充字（-開頭的不收）
格式：'ENW1'、字數 u32、塊數 u32、各塊位移 u32[]；每 16 字一塊：第一個字存「長度＋全文」，其餘存「與前一字相同的長度、剩下的長度、剩下的字」"""
import re, struct, sys

def expand(d):
    P, S = {}, {}
    for l in open(d + '/index.aff', encoding='utf-8'):
        f = l.split()
        if len(f) >= 5 and f[0] in ('PFX', 'SFX'): (P if f[0] == 'PFX' else S).setdefault(f[1], []).append(('' if f[2] == '0' else f[2], '' if f[3] == '0' else f[3], re.compile(f[4] + '$')))
    low, cap = set(), set()
    for l in open(d + '/index.dic', encoding='utf-8'):
        w, _, fl = l.strip().replace('’', "'").partition('/')
        if not re.fullmatch(r"[A-Za-z][a-z']*", w): continue
        forms = {w} | {w[:len(w) - len(cut)] + add for c in fl if c in S and c != 'M' for cut, add, cond in S[c] if cond.search(w) and w.endswith(cut)}
        if w[0].islower(): low |= forms | {add + b for c in fl if c in P for _, add, _ in P[c] for b in forms}
        else: cap |= {x.lower() for x in forms}
    return low, cap

us, gb = expand(sys.argv[1]), expand(sys.argv[2]); low, cap = us[0] | gb[0], us[1] | gb[1]
add, drop = set(), set()
for l in open(sys.argv[4], encoding='utf-8'):
    for x in [] if l.startswith('#') else l.lower().split(): (drop if x[0] == '-' else add).add(x.lstrip('-'))
freq = {}
for l in open(sys.argv[3], encoding='utf-8-sig'):
    f = l.replace('’', "'").split()
    if len(f) > 1: freq[f[0].lower()] = int(f[1])
rare = {x for x, n in freq.items() if n >= 100000 and len(x) >= 7 and re.fullmatch('[a-z]+', x) and x not in low and x not in cap}
w = {x for x in (low | rare | add) - drop if re.fullmatch(r"[a-z][a-z']*", x) and len(x) < 40}; w -= {x for x in w if len(x) == 1 and x not in 'ai'}
s = sorted(w | {'=' + x for x in cap - w if 1 < len(x) < 40}); body = b''; off = []
for i in range(0, len(s), 16):
    off.append(len(body)); prev = s[i]; body += bytes([len(prev)]) + prev.encode()
    for x in s[i + 1:i + 16]:
        n = 0
        while n < min(len(x), len(prev)) and x[n] == prev[n]: n += 1
        body += bytes([n, len(x) - n]) + x[n:].encode(); prev = x
open(sys.argv[5], 'wb').write(b'ENW1' + struct.pack('<II', len(s), len(off)) + struct.pack(f'<{len(off)}I', *off) + body)
print(f'一般字 {len(w)}（其中 SymSpell 補 {len(rare - drop)}、補充 {len(add)}），專有名詞 {len(s) - len(w)}，{len(body) + 12 + 4 * len(off)} bytes')
