#!/usr/bin/env python3
"""open-gram (CC BY-SA 3.0) 的簡體三元統計 → 對應到本詞庫的台灣繁體詞。輸出 n<TAB>w1..wn<TAB>p"""
import sys, opencc
src, words, out = sys.argv[1:4]
cc = opencc.OpenCC('s2twp')
VAR = str.maketrans({'臺':'台','裏':'裡','爲':'為','麽':'麼','着':'著','啓':'啟','綫':'線','衆':'眾','峯':'峰','羣':'群','牀':'床'})
vocab = set(l.split('\t')[0] for l in open(words)) | set('，。？！、：；「」…～')
special = {'“':'「','”':'」','‘':'「','’':'」','……':'…','《':'「','》':'」'}
fix = {'里':'裡','后':'後','只':'只','台':'台','干':'幹','面':'面','发':'發','着':'著','了':'了','系':'系','余':'餘','云':'雲','几':'幾','丑':'醜','谷':'谷','松':'松','钟':'鐘','复':'復','制':'制','致':'致','向':'向','回':'回','当':'當','卷':'卷','出':'出','周':'週' if False else '周','杯':'杯','于':'於','与':'與','征':'徵','斗':'鬥','范':'範','冲':'沖','郁':'鬱','御':'禦','困':'困','准':'準','表':'表','种':'種','舍':'舍','板':'板','采':'採','凶':'凶','据':'據','借':'借','家':'家','才':'才','帘':'簾','布':'布','占':'佔','岳':'岳','朱':'朱','志':'志','托':'托','抵':'抵','并':'並','注':'注','游':'遊','娘':'娘','杰':'傑','弦':'弦','胡':'胡','须':'須','划':'劃','折':'折','咽':'咽','吊':'吊','伙':'夥','饥':'飢','姜':'薑','叶':'葉','吁':'籲','佣':'傭','签':'簽','历':'歷','尽':'盡','汇':'匯','获':'獲','坛':'壇','团':'團','脏':'髒','千':'千','万':'萬'}
cache = {}
def conv(w):
    r = cache.get(w)
    if r is None:
        r = special.get(w) or fix.get(w) or cc.convert(w).translate(VAR)
        if r not in vocab: r = ''
        cache[w] = r
    return r
sec = 0; n = [0]*4; kept = [0]*4
with open(out, 'w') as f:
    for l in open(src, errors='ignore'):
        if l[0] == '\\':
            sec = int(l[1]) if l[1] in '123' else 0
            continue
        if not sec: continue
        a = l.split()
        if len(a) < sec + 1: continue
        n[sec] += 1
        ws = [conv(x) for x in a[:sec]]
        if '' in ws: continue
        try: p = float(a[sec])
        except ValueError: continue
        if p <= 0: continue
        kept[sec] += 1
        f.write(f"{sec}\t{' '.join(ws)}\t{p:.9g}\n")
print('total', n, 'kept', kept, 'words mapped', sum(1 for v in cache.values() if v), '/', len(cache))
