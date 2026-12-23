#!/usr/bin/env python3
"""合併開源詞庫 → data/lexicon.tsv（詞<TAB>音節碼...<TAB>log P(讀音|詞)）與 words.txt（斷詞用）"""
import sys, os, re, collections, math, glob, json
sys.path.insert(0, os.path.dirname(__file__))
from zhuyin import *
REF, OUT, EXTRA = sys.argv[1], sys.argv[2], (sys.argv[3] if len(sys.argv) > 3 else None)
DATA = os.path.join(os.path.dirname(__file__), '..', 'data')
VAR = str.maketrans({'臺':'台','裏':'裡','爲':'為','麽':'麼','着':'著','啓':'啟','綫':'線','衆':'眾','峯':'峰','羣':'群','牀':'床'})
HAN = re.compile(r'^[\u4e00-\u9fff\u3400-\u4dbf]+$')

rd = collections.defaultdict(dict)          # word -> {reading tuple: source priority}
def add(w, rs, pri):
    w = w.translate(VAR) if len(w) > 1 else w
    if not HAN.match(w) or len(w) != len(rs): return
    ps = []
    for r in rs:
        p = parse(r)
        if p is None: return
        ps.append(code(p))
    k = tuple(ps)
    if k not in rd[w] or rd[w][k] > pri: rd[w][k] = pri

mcb = REF + '/mcbpmf/Source/Data/'
for l in open(mcb + 'BPMFMappings.txt'):
    a = l.split()
    if len(a) >= 3: add(a[0], a[1:], 0)
for l in open(REF + '/libchewing-data/dict/chewing/tsi.csv'):
    if l[0] == '#': continue
    a = l.rstrip('\n').split(',')
    if len(a) == 3 and len(a[0]) > 1: add(a[0], a[2].split(), 1)
chars = collections.defaultdict(dict)
order = 0
big5 = set()
for l in open(mcb + 'BPMFBase.txt'):
    a = l.split()
    if len(a) < 5 or not HAN.match(a[0]): continue
    p = parse(a[1])
    if p: chars[a[0]].setdefault(code(p), 0)
    if a[4].startswith('big5'): big5.add(a[0])
for l in open(REF + '/libchewing-data/dict/chewing/word.csv'):
    if l[0] == '#': continue
    a = l.rstrip('\n').split(',')
    if len(a) == 3 and HAN.match(a[0]):
        p = parse(a[2])
        if p: chars[a[0]].setdefault(code(p), 1)
prim = {}
for i, fn in enumerate(('heterophony1', 'heterophony2', 'heterophony3')):
    for l in open(mcb + fn + '.list'):
        a = l.split()
        if len(a) == 2 and parse(a[1]): prim.setdefault(a[0], []).append(code(parse(a[1])))

# 由多字詞統計每個字各讀音的使用量（等詞頻有了再加權；此處先用詞數）
freq = collections.Counter()
for fn in ('phrase.occ',):
    for l in open(mcb + fn):
        a = l.split()
        if len(a) == 2 and a[1].isdigit(): freq[a[0].translate(VAR)] += int(a[1])
for l in open(REF + '/libchewing-data/dict/chewing/tsi.csv'):
    a = l.rstrip('\n').split(',')
    if len(a) == 3 and a[1].isdigit(): freq[a[0].translate(VAR)] += int(a[1]) // 20
cr = collections.defaultdict(collections.Counter)
for w, rs in rd.items():
    f = 1 + freq.get(w, 0)
    for k in rs:
        for ch, c in zip(w, k): cr[ch][c] += f / len(rs)

# 單獨成字時的讀音機率（多音字人工校訂；數字為相對權重）
MANUAL = '''的 ㄉㄜ˙ 97 ㄉㄧˊ 2 ㄉㄧˋ 1
了 ㄌㄜ˙ 97 ㄌㄧㄠˇ 3
著 ㄓㄜ˙ 90 ㄓㄠˊ 6 ㄓㄨˋ 3 ㄓㄨㄛˊ 1 ㄓㄠ 0.3
得 ㄉㄜ˙ 75 ㄉㄟˇ 15 ㄉㄜˊ 10
地 ㄉㄧˋ 60 ㄉㄜ˙ 40
都 ㄉㄡ 96 ㄉㄨ 4
還 ㄏㄞˊ 96 ㄏㄨㄢˊ 4
和 ㄏㄢˋ 50 ㄏㄜˊ 48 ㄏㄨㄛˋ 1 ㄏㄜˋ 1
會 ㄏㄨㄟˋ 98 ㄏㄨㄟˇ 1 ㄎㄨㄞˋ 1
行 ㄒㄧㄥˊ 88 ㄏㄤˊ 12
長 ㄔㄤˊ 65 ㄓㄤˇ 35
重 ㄓㄨㄥˋ 70 ㄔㄨㄥˊ 30
種 ㄓㄨㄥˇ 90 ㄓㄨㄥˋ 10
為 ㄨㄟˊ 60 ㄨㄟˋ 40
更 ㄍㄥˋ 97 ㄍㄥ 3
只 ㄓˇ 98 ㄓ 2
當 ㄉㄤ 90 ㄉㄤˋ 10
應 ㄧㄥ 60 ㄧㄥˋ 40
把 ㄅㄚˇ 98 ㄅㄚˋ 2
將 ㄐㄧㄤ 95 ㄐㄧㄤˋ 5
教 ㄐㄧㄠ 60 ㄐㄧㄠˋ 40
便 ㄅㄧㄢˋ 98 ㄆㄧㄢˊ 2
好 ㄏㄠˇ 98 ㄏㄠˋ 2
中 ㄓㄨㄥ 97 ㄓㄨㄥˋ 3
發 ㄈㄚ 100
過 ㄍㄨㄛˋ 98 ㄍㄨㄛ˙ 2
個 ㄍㄜˋ 60 ㄍㄜ˙ 40
子 ㄗˇ 70 ㄗ˙ 30
嗎 ㄇㄚ˙ 98 ㄇㄚ 1 ㄇㄚˇ 1
吧 ㄅㄚ˙ 95 ㄅㄚ 5
呢 ㄋㄜ˙ 98 ㄋㄧˊ 1
啊 ㄚ 60 ㄚ˙ 40
呀 ㄧㄚ 60 ㄧㄚ˙ 40
啦 ㄌㄚ 55 ㄌㄚ˙ 45
喔 ㄛ 70 ㄨㄛ 28 ㄛ˙ 2
哦 ㄛˊ 60 ㄛ 30 ㄜˊ 5 ㄛˋ 5
欸 ㄟˋ 45 ㄞˇ 5 ㄟ 35 ㄟˊ 10 ㄞ 5
誒 ㄟˋ 40 ㄝˋ 30 ㄟ 20 ㄒㄧ 1
耶 ㄧㄝ 70 ㄧㄝˊ 28 ㄧㄝ˙ 2
嘛 ㄇㄚ˙ 80 ㄇㄚ 18 ㄇㄚˊ 2
麼 ㄇㄜ˙ 92 ㄇㄛˊ 5 ㄇㄚ˙ 3
什 ㄕㄣˊ 80 ㄕˊ 18 ㄕㄜˊ 2
說 ㄕㄨㄛ 98 ㄕㄨㄟˋ 1 ㄩㄝˋ 1
看 ㄎㄢˋ 98 ㄎㄢ 2
要 ㄧㄠˋ 98 ㄧㄠ 2
那 ㄋㄚˋ 85 ㄋㄜˋ 7 ㄋㄟˋ 7 ㄋㄚˇ 1
哪 ㄋㄚˇ 88 ㄋㄟˇ 7 ㄋㄜˇ 5
這 ㄓㄜˋ 88 ㄓㄟˋ 12
一 ㄧ 60 ㄧˊ 20 ㄧˋ 20
不 ㄅㄨˋ 70 ㄅㄨˊ 29 ㄅㄨ˙ 1
跟 ㄍㄣ 100
給 ㄍㄟˇ 95 ㄐㄧˇ 5
沒 ㄇㄟˊ 97 ㄇㄛˋ 3
樂 ㄌㄜˋ 80 ㄩㄝˋ 19 ㄧㄠˋ 1
數 ㄕㄨˋ 85 ㄕㄨˇ 13 ㄕㄨㄛˋ 2
量 ㄌㄧㄤˋ 75 ㄌㄧㄤˊ 25
分 ㄈㄣ 93 ㄈㄣˋ 7
少 ㄕㄠˇ 97 ㄕㄠˋ 3
空 ㄎㄨㄥ 70 ㄎㄨㄥˋ 30
間 ㄐㄧㄢ 97 ㄐㄧㄢˋ 3
處 ㄔㄨˋ 75 ㄔㄨˇ 25
調 ㄊㄧㄠˊ 65 ㄉㄧㄠˋ 35
轉 ㄓㄨㄢˇ 90 ㄓㄨㄢˋ 10
倒 ㄉㄠˋ 50 ㄉㄠˇ 50
差 ㄔㄚ 75 ㄔㄞ 12 ㄘ 1
幾 ㄐㄧˇ 98 ㄐㄧ 2
傳 ㄔㄨㄢˊ 92 ㄓㄨㄢˋ 8
彈 ㄊㄢˊ 50 ㄉㄢˋ 50
降 ㄐㄧㄤˋ 92 ㄒㄧㄤˊ 8
覺 ㄐㄩㄝˊ 88 ㄐㄧㄠˋ 12
角 ㄐㄧㄠˇ 92 ㄐㄩㄝˊ 8
藏 ㄘㄤˊ 85 ㄗㄤˋ 15
薄 ㄅㄛˊ 85 ㄅㄠˊ 15
血 ㄒㄧㄝˇ 55 ㄒㄧㄝˋ 30 ㄒㄩㄝˋ 10 ㄒㄩㄝˇ 5
熟 ㄕㄡˊ 60 ㄕㄨˊ 40
露 ㄌㄨˋ 75 ㄌㄡˋ 25
色 ㄙㄜˋ 96 ㄕㄞˇ 4
乾 ㄍㄢ 92 ㄑㄧㄢˊ 8
假 ㄐㄧㄚˇ 60 ㄐㄧㄚˋ 40
供 ㄍㄨㄥ 65 ㄍㄨㄥˋ 35
系 ㄒㄧˋ 100
奇 ㄑㄧˊ 95 ㄐㄧ 5
曾 ㄘㄥˊ 85 ㄗㄥ 15
省 ㄕㄥˇ 95 ㄒㄧㄥˇ 5
率 ㄌㄩˋ 70 ㄕㄨㄞˋ 30
單 ㄉㄢ 97 ㄕㄢˋ 2 ㄔㄢˊ 1
卡 ㄎㄚˇ 88 ㄎㄚ 8 ㄑㄧㄚˇ 4
載 ㄗㄞˋ 92 ㄗㄞˇ 8
據 ㄐㄩˋ 100
切 ㄑㄧㄝ 65 ㄑㄧㄝˋ 35
掃 ㄙㄠˇ 90 ㄙㄠˋ 10
擔 ㄉㄢ 75 ㄉㄢˋ 25
悶 ㄇㄣˋ 75 ㄇㄣ 25
累 ㄌㄟˋ 85 ㄌㄟˇ 13 ㄌㄟˊ 2
量 ㄌㄧㄤˋ 75 ㄌㄧㄤˊ 25
待 ㄉㄞˋ 70 ㄉㄞ 30
呆 ㄉㄞ 95 ㄞˊ 5
撒 ㄙㄚ 60 ㄙㄚˇ 40
散 ㄙㄢˋ 75 ㄙㄢˇ 25
兒 ㄦˊ 90 ㄦ 5 ㄦ˙ 5
吐 ㄊㄨˇ 60 ㄊㄨˋ 40
尿 ㄋㄧㄠˋ 97 ㄙㄨㄟ 3
炸 ㄓㄚˋ 60 ㄓㄚˊ 40
燙 ㄊㄤˋ 100
聽 ㄊㄧㄥ 97 ㄊㄧㄥˋ 3
與 ㄩˇ 97 ㄩˋ 2 ㄩˊ 1
期 ㄑㄧˊ 75 ㄑㄧ 25
屬 ㄕㄨˇ 95 ㄓㄨˇ 5
混 ㄏㄨㄣˋ 88 ㄏㄨㄣˊ 10 ㄏㄨㄣˇ 2
叫 ㄐㄧㄠˋ 100
誰 ㄕㄟˊ 70 ㄕㄨㄟˊ 30
您 ㄋㄧㄣˊ 100
她 ㄊㄚ 99 ㄧ 1
它 ㄊㄚ 100
牠 ㄊㄚ 100
他 ㄊㄚ 99 ㄊㄨㄛ 1
車 ㄔㄜ 97 ㄐㄩ 3
區 ㄑㄩ 98 ㄡ 2
臉 ㄌㄧㄢˇ 100
擠 ㄐㄧˇ 100
吃 ㄔ 99 ㄐㄧˊ 1
查 ㄔㄚˊ 95 ㄓㄚ 5
參 ㄘㄢ 80 ㄕㄣ 18 ㄙㄢ 1 ㄘㄣ 1
比 ㄅㄧˇ 98 ㄅㄧˋ 2
食 ㄕˊ 98 ㄙˋ 2
蛋 ㄉㄢˋ 100
相 ㄒㄧㄤ 75 ㄒㄧㄤˋ 25
興 ㄒㄧㄥ 60 ㄒㄧㄥˋ 40
創 ㄔㄨㄤˋ 95 ㄔㄨㄤ 5
盛 ㄕㄥˋ 85 ㄔㄥˊ 15
冠 ㄍㄨㄢˋ 60 ㄍㄨㄢ 40
尾 ㄨㄟˇ 97 ㄧˇ 3
仔 ㄗˇ 45 ㄗㄞˇ 45 ㄗ˙ 10
模 ㄇㄛˊ 95 ㄇㄨˊ 5
強 ㄑㄧㄤˊ 90 ㄑㄧㄤˇ 7 ㄐㄧㄤˋ 3
解 ㄐㄧㄝˇ 95 ㄐㄧㄝˋ 3 ㄒㄧㄝˋ 2
作 ㄗㄨㄛˋ 95 ㄗㄨㄛˊ 3 ㄗㄨㄛ 2
做 ㄗㄨㄛˋ 100
落 ㄌㄨㄛˋ 90 ㄌㄠˋ 5 ㄌㄚˋ 5
繫 ㄒㄧˋ 90 ㄐㄧˋ 10
雨 ㄩˇ 99 ㄩˋ 1
宿 ㄙㄨˋ 88 ㄒㄧㄡˇ 6 ㄒㄧㄡˋ 6
識 ㄕˋ 90 ㄕˊ 7 ㄓˋ 3
暈 ㄩㄣ 75 ㄩㄣˋ 25
癢 ㄧㄤˇ 100
挑 ㄊㄧㄠ 85 ㄊㄧㄠˇ 15
背 ㄅㄟˋ 80 ㄅㄟ 20
縫 ㄈㄥˊ 60 ㄈㄥˋ 40
扎 ㄓㄚˊ 60 ㄓㄚ 40
佛 ㄈㄛˊ 98 ㄈㄨˊ 2
劃 ㄏㄨㄚˋ 88 ㄏㄨㄚˊ 12
划 ㄏㄨㄚˊ 95 ㄏㄨㄚˋ 5
磨 ㄇㄛˊ 88 ㄇㄛˋ 12
鋪 ㄆㄨ 65 ㄆㄨˋ 35
舖 ㄆㄨˋ 95 ㄆㄨ 5
禁 ㄐㄧㄣˋ 88 ㄐㄧㄣ 12
勁 ㄐㄧㄣˋ 55 ㄐㄧㄥˋ 45
鑽 ㄗㄨㄢ 55 ㄗㄨㄢˋ 45
釘 ㄉㄧㄥ 65 ㄉㄧㄥˋ 35
盡 ㄐㄧㄣˋ 97 ㄐㄧㄣˇ 3
儘 ㄐㄧㄣˇ 95 ㄐㄧㄣˋ 5
正 ㄓㄥˋ 97 ㄓㄥ 3
令 ㄌㄧㄥˋ 98 ㄌㄧㄥˊ 2
任 ㄖㄣˋ 95 ㄖㄣˊ 5
石 ㄕˊ 96 ㄉㄢˋ 4
合 ㄏㄜˊ 99 ㄍㄜˇ 1
思 ㄙ 98 ㄙ˙ 2
被 ㄅㄟˋ 99 ㄆㄧ 1
祭 ㄐㄧˋ 100
曲 ㄑㄩˇ 65 ㄑㄩ 35
畜 ㄔㄨˋ 60 ㄒㄩˋ 40
殼 ㄎㄜˊ 85 ㄑㄧㄠˋ 15
圈 ㄑㄩㄢ 92 ㄐㄩㄢˋ 6 ㄐㄩㄢ 2
濕 ㄕ 100
謝 ㄒㄧㄝˋ 99 ㄒㄧㄝ˙ 1
爸 ㄅㄚˋ 97 ㄅㄚ˙ 3
媽 ㄇㄚ 97 ㄇㄚ˙ 3
們 ㄇㄣ˙ 65 ㄇㄣˊ 35
裡 ㄌㄧˇ 90 ㄌㄧ˙ 10
上 ㄕㄤˋ 97 ㄕㄤˇ 2 ㄕㄤ˙ 1
下 ㄒㄧㄚˋ 99 ㄒㄧㄚ˙ 1
'''
man = {}
for l in MANUAL.strip().split('\n'):
    a = l.split()
    man[a[0]] = [(code(parse(a[i])), float(a[i+1])) for i in range(1, len(a), 2)]

out_char = {}
for ch, rs in chars.items():
    if ch in man:
        d = dict(man[ch]); 
        for c in rs: d.setdefault(c, 0.05)
    else:
        d = {}
        tot = sum(cr[ch].values()) if ch in cr else 0
        pr = prim.get(ch, [])
        for c in rs:
            v = (cr[ch].get(c, 0) / tot) if tot else 0
            base = 0.5 if (pr and c == pr[0]) else 0.12 if c in pr else 0.02
            if not pr: base = 0.02 if len(rs) > 1 else 1.0
            d[c] = 0.6 * v + 0.4 * base + 1e-4
        if not tot and not pr:
            for i, c in enumerate(rs): d[c] = 1.0 if i == 0 else 0.3
    s = sum(d.values())
    out_char[ch] = {c: v / s for c, v in d.items()}

# 讀音推測（補充詞 / 語料新詞）
over = collections.defaultdict(list)
for l in open(DATA + '/readings.txt'):
    a = l.split()
    if l[0] != '#' and len(a) >= 2: over[a[0]].append(tuple(code(parse(x)) for x in a[1:]))
def guess(w):
    """最長匹配詞庫子詞，其餘取單字主要讀音"""
    if w in over: return over[w]
    n = len(w); best = [None] * (n + 1); best[0] = (0, ())
    for i in range(n):
        if best[i] is None: continue
        for L in range(1, n - i + 1):
            sub = w[i:i+L]
            if L == 1:
                if sub not in out_char: continue
                c = max(out_char[sub].items(), key=lambda x: x[1])[0]
                cost, r = 3.0, (c,)
            elif L < n and sub in rd:
                r = min(rd[sub].items(), key=lambda x: x[1])[0]; cost = 1.0
            elif sub in over: r = over[sub][0]; cost = 1.0
            else: continue
            v = (best[i][0] + cost, best[i][1] + r)
            if best[i+L] is None or v[0] < best[i+L][0]: best[i+L] = v
    return [best[n][1]] if best[n] else []

sup = set()
for l in open(DATA + '/supplement.txt'):
    if l[0] == '#': continue
    for w in l.split():
        w = w.translate(VAR)
        if HAN.match(w): sup.add(w)
new = 0
for w in sorted(sup):
    if w in over:
        for r in over[w]: rd[w][r] = 0
    elif w not in rd and len(w) > 1:
        for r in guess(w): rd[w][r] = 2; new += 1
print('supplement', len(sup), 'new', new)
nx = 0
if EXTRA and os.path.exists(EXTRA):
    for l in open(EXTRA):
        w = l.split()[0].translate(VAR)
        if HAN.match(w) and len(w) > 1 and w not in rd:
            for r in guess(w): rd[w][r] = 3; nx += 1
print('extra', nx)

# 一、不 變調；輕聲/本調並存
YI, BU = '一', '不'
T = lambda c, t: c - c % 6 + t
def variants(w, k):
    res = {k: 0.0}
    for i, ch in enumerate(w):
        opts = None
        if ch == YI and k[i] // 6 == code((0,1,0,1)) // 6: opts = (1, 2, 4)
        elif ch == BU and k[i] // 6 == code((1,2,0,4)) // 6: opts = (4, 2)
        if opts:
            for r in list(res):
                for t in opts: res.setdefault(r[:i] + (T(r[i], t),) + r[i+1:], -0.7 if t != r[i] % 6 else 0.0)
    return res
n = 0
with open(OUT + '/lexicon.tsv', 'w') as f:
    for ch in sorted(out_char):
        for c, p in sorted(out_char[ch].items(), key=lambda x: -x[1]):
            f.write(f'{ch}\t{c}\t{math.log(p):.4f}\n'); n += 1
    for w in sorted(rd):
        if len(w) < 2: continue
        allr = {}
        for k, pri in rd[w].items():
            for r, lp in variants(w, k).items():
                if r not in allr or allr[r] < lp: allr[r] = lp
        for r, lp in sorted(allr.items(), key=lambda x: -x[1])[:12]:
            f.write(f"{w}\t{' '.join(map(str, r))}\t{lp:.4f}\n"); n += 1
with open(OUT + '/words.txt', 'w') as f:
    for ch in sorted(out_char): f.write(f"{ch}\t{freq.get(ch,0)}\n")
    for w in sorted(rd):
        if len(w) > 1: f.write(f"{w}\t{freq.get(w,0)}\n")
json.dump(sorted(big5), open(OUT + '/big5.json', 'w'), ensure_ascii=False)
print('chars', len(out_char), 'words', len(rd), 'readings', n)
