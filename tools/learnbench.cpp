// 學習效果實測：逐句輸入，選錯就由「使用者」改正再送出；接著把同樣的句子再打一次
// 用法：learnbench model file.tsv n [-fix百分比]
#include "../engine/composer.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
using namespace ss;
struct Item { std::u16string s; std::vector<int> r; };
static KeyInput ki(char c) { KeyInput k; k.ch = char16_t(c); k.vk = c == ' ' ? VK_SPACE_ : (c >= 'a' && c <= 'z') ? c - 32 : 0; k.shift = c && strchr("<>?!:\"{}()~", c); return k; }
static char punctKey(char16_t c) { switch (c) { case u'，': return '<'; case u'。': return '>'; case u'？': return '?'; case u'！': return '!'; case u'：': return ':'; case u'；': return '"'; case u'、': return '\''; case u'「': return '['; case u'」': return ']'; case u'（': return '('; case u'）': return ')'; case u'～': return '~'; } return 0; }
int main(int c, char** v) {
  Model m; std::string er; if (!m.open(v[1], &er)) return 1; int lim = atoi(v[3]); int fixp = 100; for (int i = 4; i < c; i++) if (!strncmp(v[i], "-fix", 4)) fixp = atoi(v[i] + 4);
  std::vector<Item> items; { std::ifstream f(v[2]); std::string l; while (std::getline(f, l) && int(items.size()) < lim) { size_t t = l.find('\t'); Item it; it.s = toUtf16(l.substr(0, t)); const char* p = l.c_str() + t; char* e; while (true) { long x = strtol(p, &e, 10); if (e == p) break; it.r.push_back(int(x)); p = e; } items.push_back(it); } }
  Settings cfg; cfg.ghostLocal = cfg.hintBar = false; cfg.maxLen = 200; const Layout L = LAYOUT_DACHEN; std::mt19937 rng(3);
  UserModel um(m), none(m);
  auto run = [&](UserModel* u, bool learn, const char* name, bool correct) {
    cfg.learn = learn; Session s(m, u, &cfg); long tot = 0, err = 0, n = 0, ok = 0, fixd = 0, half[2] = {0, 0}, ht[2] = {0, 0}; size_t idx = 0;
    for (auto& it : items) {
      idx++; std::string ks; size_t ri = 0; bool bad = false; std::u16string truth;
      for (char16_t ch : it.s) { truth += ch; if (!isHan(ch)) { char q = punctKey(ch); if (!q) { bad = true; break; } ks += q; continue; } Syl y = sylDecode(it.r[ri++]); auto put = [&](int a, int x) { ks += keyChar(L, uint8_t(a << 5 | x)); }; if (y.i) put(K_INI, y.i); if (y.m) put(K_MED, y.m); if (y.f) put(K_FIN, y.f); if (y.t == 1) put(K_END, 0); else put(K_TONE, y.t); }
      if (bad || truth.size() < 3) continue;
      std::u16string com; s.forgetContext(); for (char k : ks) s.onKey(ki(k), &com);
      std::u16string o = s.fullText(); if (o.size() != truth.size()) { s.reset(); continue; }
      long e = 0, h = 0; for (size_t i = 0; i < o.size(); i++) { h += isHan(truth[i]); e += o[i] != truth[i]; } tot += h; err += e; n++; ok += e == 0; int hf = idx * 2 > items.size(); half[hf] += e; ht[hf] += h;
      if (correct && int(rng() % 100) < fixp) for (int pass = 0; pass < 4; pass++) { o = s.fullText(); bool any = false; for (size_t i = 0; i < o.size() && int(i) < s.cellCount(); i++) if (o[i] != truth[i]) { s.correctCell(int(i), truth[i]); fixd++; any = true; break; } if (!any) break; }
      KeyInput en; en.vk = VK_RETURN_; s.onKey(en, &com);
    }
    printf("%-22s 字錯率 %.2f%%  整句全對 %.1f%%  (%ld 句，改了 %ld 個字；前半 %.2f%% 後半 %.2f%%)\n", name, 100.0 * err / tot, 100.0 * ok / n, n, fixd, 100.0 * half[0] / ht[0], 100.0 * half[1] / ht[1]); fflush(stdout);
  };
  run(&none, false, "不學習", false);
  run(&um, true, "第一次打（邊打邊改）", true);
  run(&um, true, "同樣句子第二次打", true);
  run(&um, false, "第三次", false);
}
