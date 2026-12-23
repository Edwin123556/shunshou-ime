"""注音音節工具：與 C++ 引擎共用同一套編碼。"""
INI = 'ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙ'          # 1..21
MED = 'ㄧㄨㄩ'                                             # 1..3
FIN = 'ㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ'                           # 1..13
TONE = {'': 1, 'ˊ': 2, 'ˇ': 3, 'ˋ': 4, '˙': 5}             # 0=未輸入
TONE_CH = {1: '', 2: 'ˊ', 3: 'ˇ', 4: 'ˋ', 5: '˙'}

def parse(s):
    """'ㄓㄨㄥˋ' -> (ini, med, fin, tone)；不合法回 None"""
    i = m = f = 0
    t = 1
    s = s.replace('一', 'ㄧ').replace('｜', 'ㄧ').replace('丨', 'ㄧ')
    if s.startswith('˙'): s = s[1:] + '˙'
    for ch in s:
        if ch in INI:
            if i or m or f: return None
            i = INI.index(ch) + 1
        elif ch in MED:
            if m or f: return None
            m = MED.index(ch) + 1
        elif ch in FIN:
            if f: return None
            f = FIN.index(ch) + 1
        elif ch in TONE: t = TONE[ch]
        else: return None
    if not (i or m or f): return None
    return i, m, f, t

def code(p):
    return ((p[0] * 4 + p[1]) * 14 + p[2]) * 6 + p[3]

def decode(c):
    t = c % 6; c //= 6
    f = c % 14; c //= 14
    return c // 4, c % 4, f, t

def text(p):
    return (INI[p[0]-1] if p[0] else '') + (MED[p[1]-1] if p[1] else '') + (FIN[p[2]-1] if p[2] else '') + TONE_CH.get(p[3], '')
