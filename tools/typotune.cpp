// 調整按錯鍵的代價：每句只解碼一次。用法：typotune model 檔案[,檔案] n -t0/1(免聲調) [-p名稱=值]...
#include "../engine/composer.h"
#include <algorithm>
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
static char punctKey(char16_t c) { switch (c) { case u'，': return '<'; case u'。': return '>'; case u'？': return '?'; case u'！': return '!'; case u'：': return ':'; case u'；': return '"'; case u'、': return '\''; case u'「': return '['; case u'」': return ']'; case u'（': return '('; case u'）': return ')'; case u'～': return '~'; } return 0; }
static std::vector<Key> feed(const std::string& ks) {      // 與組字流程相同的按鍵規則，但不解碼
  std::vector<Key> k; bool ty = false;
  for (char c : ks) {
    bool pend = !k.empty() && k.back().sym(); Key q;
    if (c == ' ') { if (pend && ty) q.t = K_END; else { q.t = K_LIT; q.ch = ' '; } k.push_back(q); ty = false; continue; }
    if (!strchr("<>?!:\"{}()~", c) && layoutKey(LAYOUT_DACHEN, c, &q)) { if (q.t == K_TONE) { if (pend) { k.push_back(q); ty = false; } } else { if (!ty && !k.empty()) q.brk = true; k.push_back(q); ty = true; } continue; }
    q.t = K_LIT; q.ch = c == '<' ? u'，' : c == '>' ? u'。' : c == '?' ? u'？' : c == '!' ? u'！' : u'、'; k.push_back(q); ty = false;
  }
  return k;
}
struct Case { std::vector<Key> k; std::u16string truth; int err; };
int main(int c, char** v) {
  Model m; std::string er; if (!m.open(v[1], &er)) return 1;
  int lim = atoi(v[3]); bool notone = !strcmp(v[4], "-t1"); float nt = 5.f; bool dump = false; int beam = 36;
  for (int i = 5; i < c; i++) { std::string a = v[i]; if (a == "-v") { dump = true; continue; } size_t q = a.find('='); float x = float(atof(a.c_str() + q + 1)); a = a.substr(2, q - 2); Tuning& t = tune();
#define P(n) if (a == #n) t.n = x;
    P(t_sub) P(t_trans) P(t_perm) P(t_omit) P(t_dup) P(t_ins) P(t_far) P(t_valid) P(t_single) P(t_uni) P(t_untoned) if (a == "nt") nt = x; if (a == "beam") beam = int(x); }
  std::vector<Case> cs; Settings cfg; cfg.ghostLocal = cfg.hintBar = cfg.learn = cfg.fixTypos = false; cfg.maxLen = 200; const Layout L = LAYOUT_DACHEN;
  std::string fl = v[2]; size_t fp = 0; std::mt19937 rng(11); auto R = [&](int n) { return int(rng() % unsigned(n)); };
  while (fp < fl.size()) {
    size_t z = fl.find(',', fp); if (z == std::string::npos) z = fl.size(); std::ifstream f(fl.substr(fp, z - fp)); fp = z + 1; std::string l; int cnt = 0;
    while (std::getline(f, l) && (!lim || cnt < lim)) {
      size_t t = l.find('\t'); Item it; it.s = toUtf16(l.substr(0, t)); const char* p = l.c_str() + t; char* e; while (true) { long x = strtol(p, &e, 10); if (e == p) break; it.r.push_back(int(x)); p = e; }
      std::string keys; std::vector<bool> zh; size_t ri = 0; bool bad = false; std::u16string truth;
      for (char16_t ch : it.s) { if (!isHan(ch)) { char q = punctKey(ch); if (!q) { bad = true; break; } keys += q; zh.push_back(false); continue; } truth += ch; Syl y = sylDecode(it.r[ri++]); auto put = [&](int a, int x) { keys += keyChar(L, uint8_t(a << 5 | x)); zh.push_back(true); }; if (y.i) put(K_INI, y.i); if (y.m) put(K_MED, y.m); if (y.f) put(K_FIN, y.f); if (!notone) { if (y.t == 1) put(K_END, 0); else put(K_TONE, y.t); } }
      if (bad || truth.size() < 4) continue; cnt++;
      for (int w = 0; w < 2; w++) {
        std::string ks = keys; std::vector<bool> zz = zh; int kind = -1;
        if (w) { kind = R(100) < 35 ? 0 : R(65) < 25 ? 1 : R(40) < 20 ? 2 : 3; bool done = false;
          for (int tr = 0; tr < 80 && !done; tr++) { int j = R(int(ks.size())); if (!zz[size_t(j)]) continue; char a = ks[size_t(j)]; std::string nb; Key q; if (a != ' ') { layoutKey(L, a, &q); for (int b = 33; b < 127; b++) { Key y; if (b >= 'A' && b <= 'Z') continue; if (layoutKey(L, char(b), &y) && nearKeys(L, keyCode(q), keyCode(y))) nb += char(b); } }
            if (kind == 0) { if (nb.empty()) continue; ks[size_t(j)] = nb[size_t(R(int(nb.size())))]; done = true; }
            else if (kind == 1) { if (j + 1 >= int(ks.size()) || !zz[size_t(j + 1)] || ks[size_t(j + 1)] == a) continue; std::swap(ks[size_t(j)], ks[size_t(j + 1)]); done = true; }
            else if (kind == 2) { ks.erase(size_t(j), 1); done = true; }
            else { if (a == ' ') continue; char x = R(2) || nb.empty() ? a : nb[size_t(R(int(nb.size())))]; ks.insert(size_t(j) + 1, 1, x); done = true; } } }
        cs.push_back({feed(ks), truth, kind});
      }
    }
  }
  Decoder d(m, nullptr); DecodeOptions o; o.typo = true; o.beam = beam; long tot[2] = {0, 0}, e[2] = {0, 0}, n[2] = {0, 0}, ok[2] = {0, 0}, kn[4] = {0}, kk[4] = {0};
  for (auto& q : cs) {
    int toned = 0, loose = 0; const auto& k = q.k; for (size_t i = 0; i < k.size(); i++) { if (k[i].toneEnd()) toned++; else if (k[i].sym() && (i + 1 == k.size() || k[i + 1].t == K_LIT || (k[i + 1].sym() && (k[i + 1].t <= k[i].t || k[i + 1].brk)))) loose++; }
    o.spaceTone = loose > 0 ? 2.f : 6.5f; o.noTone = toned >= 4 * loose && toned >= 2 ? nt : 0.f; int w = q.err >= 0;
    d.decode(k, {}, LmState(), o); std::u16string b; for (auto& x : d.best()) for (char16_t ch : x.text) if (isHan(ch) || (ch >= 0x3105 && ch <= 0x3129)) b += ch;
    int z = editDist(q.truth, b); tot[w] += long(q.truth.size()); e[w] += z; n[w]++; ok[w] += z == 0; if (w) { kn[q.err]++; kk[q.err] += z == 0; }
    if (dump && z) printf("%d %s | %s\n", q.err, toUtf8(q.truth).c_str(), toUtf8(b).c_str());
  }
  printf("沒錯 %.2f/%.1f  錯一鍵 %.2f/%.1f  [隔壁%.0f 顛倒%.0f 漏%.0f 多%.0f]", 100.0 * (tot[0] - e[0]) / tot[0], 100.0 * ok[0] / n[0], 100.0 * (tot[1] - e[1]) / tot[1], 100.0 * ok[1] / n[1], 100.0 * kk[0] / kn[0], 100.0 * kk[1] / kn[1], 100.0 * kk[2] / kn[2], 100.0 * kk[3] / kn[3]);
  for (int i = 5; i < c; i++) printf(" %s", v[i]);
  printf("\n");
}
