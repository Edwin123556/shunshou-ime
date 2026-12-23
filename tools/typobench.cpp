// 按錯鍵實測：以真正的組字流程逐鍵輸入，每句故意弄錯 N 個鍵，看整句能不能自動修好
// 用法：typobench model.dat file.tsv [-n句數] [-e每句錯幾個] [-notone] [-v] [-p名稱=值]
#include "../engine/composer.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
using namespace ss;
struct Item { std::u16string s; std::vector<int> r; };
static int editDist(const std::u16string& a, const std::u16string& b) {
  std::vector<int> p(b.size() + 1), q(b.size() + 1); for (size_t j = 0; j <= b.size(); j++) p[j] = int(j);
  for (size_t i = 1; i <= a.size(); i++) { q[0] = int(i); for (size_t j = 1; j <= b.size(); j++) q[j] = std::min({p[j] + 1, q[j - 1] + 1, p[j - 1] + (a[i - 1] != b[j - 1])}); std::swap(p, q); } return p[b.size()];
}
static KeyInput ki(char c) {
  KeyInput k; k.ch = char16_t(c); k.vk = c == ' ' ? VK_SPACE_ : (c >= 'a' && c <= 'z') ? c - 32 : 0; k.shift = strchr("<>?!:\"{}()~", c) && c; return k;
}
static char punctKey(char16_t c) { switch (c) { case u'，': return '<'; case u'。': return '>'; case u'？': return '?'; case u'！': return '!'; case u'：': return ':'; case u'；': return '"'; case u'、': return '\''; case u'「': return '['; case u'」': return ']'; case u'（': return '('; case u'）': return ')'; case u'～': return '~'; } return c > 32 && c < 127 ? 0 : 0; }
int main(int c, char** v) {
  Model m; std::string err; if (!m.open(v[1], &err)) { fprintf(stderr, "%s\n", err.c_str()); return 1; }
  int lim = 0, E = 1, seed = 7, ord = 0; bool notone = false, show = false; const char* only = nullptr;
  for (int i = 3; i < c; i++) {
    std::string a = v[i];
    if (a.compare(0, 2, "-n") == 0 && a != "-notone") lim = atoi(a.c_str() + 2); else if (a.compare(0, 2, "-e") == 0) E = atoi(a.c_str() + 2); else if (a == "-notone") notone = true; else if (a == "-v") show = true; else if (a.compare(0, 2, "-o") == 0) ord = atoi(a.c_str() + 2); else if (a.compare(0, 2, "-s") == 0) seed = atoi(a.c_str() + 2); else if (a.compare(0, 2, "-k") == 0) only = v[i] + 2;
    else if (a.compare(0, 2, "-p") == 0) { size_t q = a.find('='); float x = float(atof(a.c_str() + q + 1)); a = a.substr(2, q - 2); Tuning& t = tune();
#define P(n) if (a == #n) t.n = x;
      P(t_sub) P(t_trans) P(t_perm) P(t_omit) P(t_dup) P(t_ins) P(t_far) P(t_valid) P(t_single) P(t_uni) P(t_untoned)
    }
  }
  std::vector<Item> items; { std::ifstream f(v[2]); std::string l; while (std::getline(f, l)) { size_t t = l.find('\t'); Item it; it.s = toUtf16(l.substr(0, t)); const char* p = l.c_str() + t; char* e; while (true) { long x = strtol(p, &e, 10); if (e == p) break; it.r.push_back(int(x)); p = e; } items.push_back(it); } }
  if (lim && int(items.size()) > lim) items.resize(size_t(lim));
  Settings cfg; cfg.ghostLocal = false; cfg.hintBar = false; cfg.learn = false; cfg.maxLen = 200; const Layout L = LAYOUT_DACHEN;
  static const char* KIND[] = {"按到隔壁", "順序顛倒", "漏按", "多按"};
  long tot = 0, er[2] = {0, 0}, ok[2] = {0, 0}, nS = 0; long kn[4] = {0}, kok[4] = {0}, kok0[4] = {0}; double us[2] = {0, 0}, mx[2] = {0, 0}; long nk = 0; long fixedN = 0;
  std::mt19937 rng((unsigned)seed); auto R = [&](int n) { return int(rng() % unsigned(n)); };
  for (auto& it : items) {
    std::string keys; std::vector<bool> zh; size_t ri = 0; bool bad = false; std::u16string truth;
    for (char16_t ch : it.s) {
      if (!isHan(ch)) { char p = punctKey(ch); if (!p) { bad = true; break; } keys += p; zh.push_back(false); continue; }
      truth += ch; Syl y = sylDecode(it.r[ri++]); auto put = [&](int t, int x) { if (x || t == K_END) { keys += keyChar(L, uint8_t(t << 5 | x)); zh.push_back(true); } };
      size_t k0 = keys.size(); if (y.i) put(K_INI, y.i); if (y.m) put(K_MED, y.m); if (y.f) put(K_FIN, y.f); if (ord && R(100) < ord) std::shuffle(keys.begin() + long(k0), keys.end(), rng); if (!notone) { if (y.t == 1) put(K_END, 0); else put(K_TONE, y.t); }
    }
    if (bad || truth.size() < 4) continue;
    int kind = -1;
    for (int e = 0; e < E; e++) {
      int k = only ? atoi(only) : (R(100) < 35 ? 0 : R(65) < 25 ? 1 : R(40) < 20 ? 2 : 3); bool done = false;
      for (int tr = 0; tr < 60 && !done; tr++) {
        int j = R(int(keys.size())); if (!zh[size_t(j)]) continue; char a = keys[size_t(j)]; std::string nb; Key q; if (a != ' ') { layoutKey(L, a, &q); for (int b = 33; b < 127; b++) { Key z; if (b >= 'A' && b <= 'Z') continue; if (layoutKey(L, char(b), &z) && nearKeys(L, keyCode(q), keyCode(z))) nb += char(b); } }
        if (k == 0) { if (nb.empty()) continue; keys[size_t(j)] = nb[size_t(R(int(nb.size())))]; done = true; }
        else if (k == 1) { if (j + 1 >= int(keys.size()) || !zh[size_t(j + 1)] || keys[size_t(j + 1)] == a) continue; std::swap(keys[size_t(j)], keys[size_t(j + 1)]); done = true; }
        else if (k == 2) { keys.erase(size_t(j), 1); zh.erase(zh.begin() + j); done = true; }
        else { if (a == ' ') continue; char x = R(2) || nb.empty() ? a : nb[size_t(R(int(nb.size())))]; keys.insert(size_t(j) + 1, 1, x); zh.insert(zh.begin() + j + 1, true); done = true; }
      }
      kind = k;
    }
    nS++; tot += long(truth.size()); std::u16string res[2];
    for (int w = 0; w < 2; w++) {
      cfg.fixTypos = w == 1; Session s(m, nullptr, &cfg); std::u16string com;
      for (char k : keys) { auto t0 = std::chrono::steady_clock::now(); s.onKey(ki(k), &com); double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); us[w] += t; mx[w] = std::max(mx[w], t); if (w) nk++; }
      s.settle(); std::u16string o = com + s.fullText(), b; for (auto ch : o) if (isHan(ch) || (ch >= 0x3105 && ch <= 0x3129)) b += ch; int d = editDist(truth, b); er[w] += d; ok[w] += d == 0; res[w] = o; if (w) fixedN += s.fixes() > 0;
      if (kind >= 0 && d == 0) (w ? kok : kok0)[kind]++;
    }
    if (kind >= 0) kn[kind]++;
    if (show && (E ? res[1] != it.s : res[0] != res[1])) printf("  %s\n    原 %s\n    修 %s   [%s]\n", toUtf8(it.s).c_str(), toUtf8(res[0]).c_str(), toUtf8(res[1]).c_str(), keys.c_str());
  }
  if (ord) printf("[%d%% 的字不照順序] ", ord);
  printf("%s 每句錯%d鍵 %ld句 | 不修 字%.2f%% 句%.1f%% | 自動修 字%.2f%% 句%.1f%% | 有修正的句子 %.1f%% | 每鍵 %.2f→%.2f ms 最慢 %.1f→%.1f\n", notone ? "免聲調" : "全注音", E, nS, 100.0 * (tot - er[0]) / tot, 100.0 * ok[0] / nS, 100.0 * (tot - er[1]) / tot, 100.0 * ok[1] / nS, 100.0 * fixedN / nS, us[0] / nk, us[1] / nk, mx[0], mx[1]);
  if (E == 1) { printf("   "); for (int k = 0; k < 4; k++) if (kn[k]) printf(" %s %.0f%%→%.0f%%", KIND[k], 100.0 * kok0[k] / kn[k], 100.0 * kok[k] / kn[k]); printf("（整句全對）\n"); }
}
