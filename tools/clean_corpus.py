#!/usr/bin/env python3
"""把各種原始語料清成「一行一句」的台灣繁體純文字。
輸出：corpus/<name>.txt。英文字詞→<E>，數字→<N>，標點統一全形。"""
import sys, os, re, json, csv, html, glob, unicodedata, multiprocessing as mp
import opencc

REF, OUT = sys.argv[1], sys.argv[2]
ONLY = set(sys.argv[3:])
S2T = opencc.OpenCC('s2twp')

# 台灣慣用字形
VAR = str.maketrans({'臺':'台','裏':'裡','爲':'為','麽':'麼','衹':'只','綫':'線','羣':'群','牀':'床','啓':'啟','啟':'啟',
 '卽':'即','眞':'真','敎':'教','説':'說','衆':'眾','峯':'峰','踪':'蹤','秘':'祕' if False else '秘','猪':'豬','鷄':'雞','囘':'回',
 '⼀':'一','麪':'麵','嘆':'嘆','鈎':'鉤','晒':'曬','温':'溫','産':'產','歴':'歷','吿':'告','强':'強','冲':'沖','凉':'涼','减':'減',
 '决':'決','况':'況','净':'淨','凑':'湊','厠':'廁','厨':'廚','双':'雙','叠':'疊','呌':'叫','喫':'吃','巿':'市','幷':'並','恒':'恆',
 '户':'戶','抜':'拔','掛':'掛','搧':'搧','摀':'摀','毎':'每','没':'沒','牠':'牠','犂':'犁','甞':'嘗','疎':'疏','稅':'稅','税':'稅',
 '粧':'妝','絶':'絕','緑':'綠','縂':'總','胆':'膽','脚':'腳','舖':'鋪' if False else '舖','葯':'藥','蔴':'麻','虽':'雖','衞':'衛','覇':'霸',
 '讃':'讚','踴':'踴','逹':'達','郞':'郎','銭':'錢','鏽':'鏽','閲':'閱','隣':'鄰','靑':'青','顔':'顏','髙':'高','鬪':'鬥','麵':'麵','黄':'黃','黒':'黑'})

HAN = r'\u4e00-\u9fff\u3400-\u4dbf'
RE_HAN = re.compile(f'[{HAN}]')
RE_LAT = re.compile(r"[A-Za-zÀ-ÿ][A-Za-zÀ-ÿ0-9'’&+#._/-]*")
RE_NUM = re.compile(r"\d[\d,.:/%-]*")
RE_KEEP = re.compile(f'[^{HAN}，。？！、；：「」…～<>EN]+')
RE_URL = re.compile(r'https?://\S+|www\.\S+|\S+@\S+\.\S+')
PMAP = str.maketrans({',':'，','?':'？','!':'！',':':'：',';':'；','~':'～','﹐':'，','﹑':'、','﹔':'；','﹕':'：','﹖':'？','﹗':'！','．':'。','｡':'。','､':'、',
  '(':' ',')':' ','（':' ','）':' ','『':'「','』':'」','“':'「','”':'」','"':' ','〈':'「','〉':'」','《':'「','》':'」','【':'「','】':'」','—':'，','–':'，'})
SIMP = set('们这个来时说对为国会后发开关东车门问间见现觉观视听话语议论讲许该请读谁调谈谢证识词译试诉诊费资质贵买卖员红经给统继续绝结组细织终约级纪线练线钱铁银错长张强当应点热爱样业义乐书习乡')
SIMP -= set('个来为国会后发关东门问间见当点义乐')  # 只留幾乎不會出現在繁體的

def norm(s):
    s = html.unescape(s)
    s = RE_URL.sub(' ', s)
    s = unicodedata.normalize('NFKC', s)
    s = s.replace('...', '…').replace('。。', '…').replace('……','…')
    s = re.sub(r'(?<=[%s])\.' % HAN, '。', s)
    s = s.translate(VAR)
    s = RE_LAT.sub('<E>', s)
    s = RE_NUM.sub('<N>', s)
    s = s.translate(PMAP)
    s = re.sub(r'[…]{2,}', '…', s); s = re.sub(r'([？！～。，])\1+', r'\1', s)
    return s

def emit(text, out, minhan=2, maxlen=400):
    for seg in re.split(r'[\n\r\t\u3000]+|(?<=[。？！…])', text):
        seg = seg.strip()
        if len(RE_HAN.findall(seg)) < minhan: continue
        # 中文之間的空白視為停頓（PTT/字幕習慣），轉成分段
        for p in re.split(r'\s{1,}', re.sub(r'\s*(<[EN]>)\s*', r'\1', seg)):
            p = RE_KEEP.sub('', p)
            p = re.sub(r'^[，。、；：…～」！？]+', '', p)
            if len(RE_HAN.findall(p)) >= minhan and len(p) <= maxlen:
                out.append(p)

def is_simp(s):
    return sum(ch in SIMP for ch in s) >= 2

def dedupe(lines, maxdup=1):
    seen = {}
    for l in lines:
        c = seen.get(l, 0)
        if c < maxdup: yield l
        seen[l] = c + 1

def write(name, lines, maxdup=1):
    n = c = 0
    with open(os.path.join(OUT, name + '.txt'), 'w') as f:
        for l in dedupe(lines, maxdup):
            f.write(l + '\n'); n += 1; c += len(RE_HAN.findall(l))
    print(f'{name}: {n} lines, {c/1e6:.2f}M han', flush=True)

def do_ptt():
    out = []
    for l in open(f'{REF}/ptt/data/Gossiping-QA-Dataset.txt', errors='ignore'):
        if is_simp(l): continue
        for p in l.rstrip('\n').split('\t'): emit(norm(p), out)
    for row in csv.reader(open(f'{REF}/ptt/data/Gossiping-QA-Dataset-2_0.csv', errors='ignore')):
        for p in row:
            if not is_simp(p): emit(norm(p), out)
    write('ptt', out)

def do_archive():
    out = []
    for fn in glob.glob(f'{REF}/archive/*.xml'):
        t = open(fn, errors='ignore').read()
        for p in re.findall(r'<p>(.*?)</p>', t, re.S):
            p = re.sub(r'<[^>]+>', '', p)
            if len(RE_HAN.findall(p)) >= 2 and not is_simp(p): emit(norm(p), out)
    write('archive', out, 2)

def do_drcd():
    out = []
    for fn in glob.glob(f'{REF}/drcd/DRCD_*.json'):
        d = json.load(open(fn))
        for a in d['data']:
            for p in a['paragraphs']:
                emit(norm(p['context']), out)
                for q in p.get('qas', []): emit(norm(q['question']), out)
    write('drcd', out)

def do_tech():
    out = []
    files = glob.glob(f'{REF}/mdn/files/zh-tw/**/*.md', recursive=True)
    for fn in files:
        t = open(fn, errors='ignore').read()
        t = re.sub(r'^---.*?---', '', t, flags=re.S)
        t = re.sub(r'```.*?```', '\n', t, flags=re.S)
        t = re.sub(r'\{\{.*?\}\}', '', t, flags=re.S)
        t = re.sub(r'!?\[([^\]]*)\]\([^)]*\)', r'\1', t)
        t = re.sub(r'`[^`\n]*`', 'X', t); t = re.sub(r'<[^>\n]+>', '', t); t = re.sub(r'[*_#>|]', ' ', t)
        for l in t.split('\n'):
            if not is_simp(l): emit(norm(l), out)
    for fn in glob.glob(f'{REF}/ffl10n/zh-TW/**/*.ftl', recursive=True) + glob.glob(f'{REF}/ffl10n/zh-TW/**/*.properties', recursive=True):
        for l in open(fn, errors='ignore'):
            if '=' in l and not l.startswith('#'):
                v = re.sub(r'\{[^}]*\}|%\d?\$?S', 'X', l.split('=',1)[1]); v = re.sub(r'<[^>]+>', '', v)
                emit(norm(v), out)
    write('tech', out)

def po_msgs(fn):
    cur=None; buf=[]
    for l in open(fn, errors='ignore'):
        l=l.strip()
        if l.startswith('msgstr'):
            cur=True; buf=[]; m=re.search(r'"(.*)"$', l); buf.append(m.group(1) if m else '')
        elif l.startswith('"') and cur: buf.append(l[1:-1])
        else:
            if cur and buf: yield ''.join(buf)
            cur=None
    if cur and buf: yield ''.join(buf)

def do_tech2():
    out=[]
    def put(v):
        v=v.replace('\\n','\n').replace('\\"','"')
        v=re.sub(r':[a-z:]+:`~?!?([^`<]*)(?:<[^`>]*>)?`', r'\1', v); v=re.sub(r'``[^`]*``|`[^`]*`', 'X', v)
        v=re.sub(r'<[^>]+>', '', v); v=re.sub(r'%\(?\w*\)?[sd@]|%\d+\$?[sd]?|\{[^}]*\}|\$\w+', 'X', v); v=re.sub(r'[*_~&]', '', v)
        for l in v.split('\n'):
            if not is_simp(l): emit(norm(l), out)
    for fn in glob.glob(f'{REF}/pydoc/**/*.po', recursive=True)+glob.glob(f'{REF}/lotr/source/zh-TW/**/*.po', recursive=True):
        for m in po_msgs(fn): put(m)
    def walk(o):
        if isinstance(o, str): put(o)
        elif isinstance(o, dict):
            for v in o.values(): walk(v)
        elif isinstance(o, list):
            for v in o: walk(v)
    for fn in glob.glob(f'{REF}/vscloc/i18n/vscode-language-pack-zh-hant/**/*.json', recursive=True):
        try: walk(json.load(open(fn)))
        except Exception as e: pass
    for fn in glob.glob(f'{REF}/aosp/**/values-zh-rTW/*.xml', recursive=True):
        t=open(fn, errors='ignore').read()
        for m in re.findall(r'<(?:string|item)[^>]*>(.*?)</(?:string|item)>', t, re.S): put(html.unescape(re.sub(r'<[^>]+>','',m)))
    for fn in glob.glob(f'{REF}/fcc/**/*.md', recursive=True):
        t=re.sub(r'```.*?```','',open(fn, errors='ignore').read(), flags=re.S)
        for l in t.split('\n'): put(l)
    write('tech2', out)

def wiki_plain(t):
    if t[:40].upper().startswith('#REDIRECT') or t.startswith('#重定向'): return ''
    t = re.sub(r'<!--.*?-->', '', t, flags=re.S)
    t = re.sub(r'<ref[^>/]*/>', '', t); t = re.sub(r'<ref.*?</ref>', '', t, flags=re.S|re.I)
    t = re.sub(r'<(math|gallery|timeline|code|syntaxhighlight|table)[^>]*>.*?</\1>', '', t, flags=re.S|re.I)
    for _ in range(6):
        t2 = re.sub(r'\{\{[^{}]*\}\}', '', t)
        if t2 == t: break
        t = t2
    t = re.sub(r'\{\|.*?\|\}', '', t, flags=re.S)
    def conv(m):
        b = m.group(1)
        for k in ('zh-tw:', 'zh-hant:', 'zh-hk:', 'zh-cn:', 'zh-hans:'):
            i = b.find(k)
            if i >= 0: return re.split(r';', b[i+len(k):])[0]
        return b.split('|')[-1]
    t = re.sub(r'-\{(.*?)\}-', conv, t)
    t = re.sub(r'\[\[(?:File|Image|Category|文件|檔案|档案|分類|分类|圖像|图像)[^\[\]]*(?:\[\[[^\]]*\]\][^\[\]]*)*\]\]', '', t, flags=re.I)
    t = re.sub(r'\[\[[^\]|]*\|([^\]]*)\]\]', r'\1', t); t = re.sub(r'\[\[([^\]]*)\]\]', r'\1', t)
    t = re.sub(r'\[https?://\S+ ?([^\]]*)\]', r'\1', t)
    t = re.sub(r"'{2,}", '', t); t = re.sub(r'<[^>\n]+>', '', t)
    t = re.sub(r'^[=].*$', '', t, flags=re.M)
    t = re.sub(r'^[*#:;|!].*$', '', t, flags=re.M)
    return t

def wiki_file(fn):
    try: t = open(fn, errors='ignore').read()
    except Exception: return []
    t = wiki_plain(t)
    if len(t) < 80: return []
    out = []
    emit(norm(S2T.convert(t)), out, minhan=5)
    return out

def do_wiki():
    files = glob.glob(f'{REF}/wiki/**/*.wikitext', recursive=True)
    print('wiki files', len(files))
    seen = set(); n = c = 0
    with open(os.path.join(OUT, 'wiki.txt'), 'w') as f, mp.Pool(2) as pool:
        for ls in pool.imap_unordered(wiki_file, files, chunksize=64):
            for l in ls:
                h = hash(l)
                if h in seen: continue
                seen.add(h); f.write(l + '\n'); n += 1; c += len(RE_HAN.findall(l))
    print(f'wiki: {n} lines, {c/1e6:.2f}M han')

def do_cv():
    out = []
    for fn in ('sentence-collector','setences','chatlogs','taipei_city_gov'):
        for l in open(f'{REF}/cv/server/data/zh-TW/{fn}.txt'):
            if not is_simp(l): emit(norm(l), out, 3)
    write('cv', out)

for k, f in list(globals().items()):
    if k.startswith('do_') and (not ONLY or k[3:] in ONLY): f()
