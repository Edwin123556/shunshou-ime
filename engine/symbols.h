#pragma once
// 全頁符號表：引擎（選取）與畫面（排版）共用。每一類分成幾段，全形、半形分開標示
#include <string>
#include <vector>
namespace ss {
struct SymSec { const char16_t* label; const char16_t* s; };
struct SymCat { const char16_t* name; std::vector<SymSec> sec; };
struct SymRow { const char16_t* label; int start, count; };      // label 只出現在每段的第一列
enum { SYM_COLS = 14 };
inline const std::vector<SymCat>& symCats() {
  static const std::vector<SymCat> C = {
    {u"常用", {{u"標點", u"，。、；：？！…—～·‧"}, {u"引號括號", u"「」『』（）【】《》〈〉“”"}, {u"半形", u",.;:?!'\"()[]<>-_/\\@#%&*+=~"}, {u"圖形", u"※→←↑↓⇒○●◎★☆□■△▲▽▼◇◆√♥♪"}, {u"單位數學", u"℃°％×÷±≠≒≦≧∞√€￥"}}},
    {u"標點", {{u"全形", u"，。、．；：？！…‥—–＿～￣‧·＂＇｀＾︰︱﹏｜／＼＃＆＊＠"}, {u"半形", u",.;:?!'\"`-_~^|/\\#&*@"}}},
    {u"括號", {{u"全形", u"「」『』（）【】〔〕《》〈〉｛｝［］“”‘’〝〞＜＞"}, {u"直排", u"﹁﹂﹃﹄︵︶︻︼︹︺︽︾︿﹀︷︸"}, {u"半形", u"()[]{}<>\"'"}}},
    {u"數學", {{u"全形", u"＋－×÷＝≠≒≡≦≧＜＞±√∞％‰∴∵∫∮∑∏∠⊥∟⊿∪∩∈∂π∽≌"}, {u"分數次方", u"½¼¾²³"}, {u"半形", u"+-*/=<>%^~()."}}},
    {u"單位金額", {{u"全形", u"＄￥￡￠€％℃℉°′″㎜㎝㎞㎡㏄㎎㎏№℡"}, {u"半形", u"$¥£¢%"}}},
    {u"箭頭圖形", {{u"箭頭", u"→←↑↓↖↗↘↙⇒⇐⇔↔"}, {u"圖形", u"○●◎□■◇◆△▲▽▼☆★♀♂♠♣♥♦♪♫☎※§¶†‡✓"}}},
    {u"數字", {{u"全形", u"０１２３４５６７８９"}, {u"半形", u"0123456789"}, {u"圈號", u"①②③④⑤⑥⑦⑧⑨⑩⑪⑫⑬⑭⑮⑯⑰⑱⑲⑳"}, {u"括號", u"⑴⑵⑶⑷⑸⑹⑺⑻⑼⑽"}, {u"羅馬", u"ⅠⅡⅢⅣⅤⅥⅦⅧⅨⅩ"}, {u"國字", u"㈠㈡㈢㈣㈤㈥㈦㈧㈨㈩"}, {u"大寫", u"零壹貳參肆伍陸柒捌玖拾佰仟萬"}}},
    {u"英文", {{u"全形", u"ＡＢＣＤＥＦＧＨＩＪＫＬＭＮＯＰＱＲＳＴＵＶＷＸＹＺ"}, {u"小寫", u"ａｂｃｄｅｆｇｈｉｊｋｌｍｎｏｐｑｒｓｔｕｖｗｘｙｚ"}, {u"希臘", u"ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩ"}, {u"小寫", u"αβγδεζηθικλμνξοπρστυφχψω"}}},
    {u"注音框線", {{u"注音", u"ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ"}, {u"聲調", u"ˊˇˋ˙ˉ"}, {u"框線", u"─│┌┐└┘├┤┬┴┼═║╔╗╚╝╠╣╦╩╬╭╮╰╯"}}},
  };
  return C;
}
inline const std::u16string& symText(int cat) { static const std::vector<std::u16string> T = [] { std::vector<std::u16string> t; for (auto& c : symCats()) { std::u16string s; for (auto& x : c.sec) s += x.s; t.push_back(s); } return t; }(); return T[size_t(cat)]; }
inline std::vector<SymRow> symRows(int cat) {
  std::vector<SymRow> r; int at = 0;
  for (auto& x : symCats()[size_t(cat)].sec) { const int n = int(std::char_traits<char16_t>::length(x.s)); for (int i = 0; i < n; i += SYM_COLS) r.push_back({i ? u"" : x.label, at + i, n - i < SYM_COLS ? n - i : SYM_COLS}); at += n; }
  return r;
}
}  // namespace ss
