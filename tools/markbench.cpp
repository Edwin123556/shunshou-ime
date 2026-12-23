// 用有標點的真實對話檢查「按空白自動補標點」：照順序一小句一小句補，看到下一小句再回頭確認
// 用法：markbench [印幾個錯誤例子] < 每行一句、上下行連續的文字
#include "../engine/mark.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>
using namespace ss;
int main(int argc, char** argv) {
  const int show = argc > 1 ? atoi(argv[1]) : 0; struct C { std::u16string t; bool ask, end; }; std::vector<C> c; std::string l;
  while (std::getline(std::cin, l)) { std::u16string cur; size_t n0 = c.size(); for (char16_t x : toUtf16(l)) if (x == u'，' || x == u'。' || x == u'？' || x == u'！' || x == u'；' || x == u'：') { if (!cur.empty()) c.push_back({cur, x == u'？', false}); cur.clear(); } else if (isHan(x) || (x > 0x20 && x < 0x7f)) cur += x; if (c.size() > n0) c.back().end = true; }
  long tp = 0, fp = 0, fn = 0, tn = 0, tp1 = 0, fp1 = 0, fn1 = 0; int a = 0, b = 0;
  for (size_t i = 0; i + 1 < c.size(); i++) {
    if (c[i].end) { const bool g = isAsk(c[i].t); tp1 += g && c[i].ask; fp1 += g && !c[i].ask; fn1 += !g && c[i].ask; }          // 句尾：後面什麼都還沒打
    const bool g = isAsk(c[i].t, c[i + 1].t); tp += g && c[i].ask; fp += g && !c[i].ask; fn += !g && c[i].ask; tn += !g && !c[i].ask;
    if (g != c[i].ask) { int& k = g ? a : b; if (k++ < show) printf("  %s【補%s】%s\n", toUtf8(c[i].t).c_str(), g ? "？ 原文不是" : "， 原文是？", toUtf8(c[i + 1].t).c_str()); }
  }
  printf("打完一句時：問句補到 %.0f%%，補的問號 %.0f%% 是對的｜接著打下一小句後：問句 %.0f%%，問號 %.0f%% 是對的，陳述句誤補 %.2f%%\n", 100. * double(tp1) / double(tp1 + fn1), 100. * double(tp1) / double(tp1 + fp1), 100. * double(tp) / double(tp + fn), 100. * double(tp) / double(tp + fp), 100. * double(fp) / double(fp + tn));
}
