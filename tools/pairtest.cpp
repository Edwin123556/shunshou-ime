// 實驗：遠距離搭配重排。pairtest model pairs.bin tsv n lambda cap
#include "../engine/decoder.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
using namespace ss;
int main(int c, char** v) {
  Model m; std::string er; if (!m.open(v[1], &er)) return 1; Decoder d(m, nullptr); int lim = atoi(v[4]); bool show = c > 5 && std::string(v[5]) == "-v";
  struct R { uint32_t w, x; float s; }; std::unordered_map<uint64_t, float> P; std::vector<float> mass; float pairs;
  { std::ifstream f(v[2], std::ios::binary); R r; P.reserve(12000000); while (f.read((char*)&r, 12)) P[uint64_t(r.w) << 20 | r.x] = r.s; std::ifstream g(std::string(v[2]) + ".mass", std::ios::binary); mass.resize(size_t(m.nWords()) + 1); g.read((char*)mass.data(), long(mass.size() * 4)); pairs = mass.back(); }
  auto S = [&](int w, int x) { auto it = P.find(uint64_t(w) << 20 | uint64_t(x)); if (it != P.end()) return it->second; float ex = mass[size_t(w)] * mass[size_t(x)] / pairs; return std::log(1.7f / (ex + 1.5f)); };
  struct C { std::vector<Word> p; std::u16string t; }; std::vector<C> cs; std::ifstream f(v[3]); std::string l; int n = 0; DecodeOptions o; o.spaceTone = 6.5f;
  struct Slot { int cur; std::vector<std::pair<int, float>> alt; bool can; }; std::vector<std::vector<Slot>> sl;
  while (std::getline(f, l) && n < lim) { size_t t = l.find('\t'); std::u16string s = toUtf16(l.substr(0, t)); const char* p = l.c_str() + t; char* e; std::vector<int> r; while (true) { long x = strtol(p, &e, 10); if (e == p) break; r.push_back(int(x)); p = e; }
    std::vector<Key> k; size_t i = 0; for (char16_t ch : s) { Key q; if (!isHan(ch)) { q.t = K_LIT; q.ch = ch; k.push_back(q); continue; } Syl y = sylDecode(r[i++]); auto z = [&](int a, int b) { Key u; u.t = uint8_t(a); u.v = uint8_t(b); k.push_back(u); }; if (y.i) z(K_INI, y.i); if (y.m) z(K_MED, y.m); if (y.f) z(K_FIN, y.f); if (y.t == 1) z(K_END, 0); else z(K_TONE, y.t); }
    d.decode(k, {}, LmState(), o); auto b = d.best(); std::vector<Slot> v2; LmState st;
    for (size_t w = 0; w < b.size(); w++) { Slot q; q.cur = b[w].id; q.can = false; LmState ns; int id = b[w].id >= 0 ? b[w].id : d.litWord(b[w].text[0]);
      if (b[w].id >= 0) { std::vector<Word> right(b.begin() + long(w) + 1, b.end()); float cs0 = 0; auto cc = d.candidates(b[w].s, b[w].e, st, right); for (auto& x : cc) if (x.id == b[w].id) cs0 = x.score; for (auto& x : cc) if (x.text.size() == b[w].text.size() && x.cost < 2.f) q.alt.push_back({x.id, x.score - cs0}); q.can = q.alt.size() > 1; }
      m.score(st, id, &ns); st = ns; v2.push_back(q); }
    cs.push_back({b, s}); sl.push_back(v2); n++; }
  long tot = 0; for (auto& x : cs) for (char16_t ch : x.t) tot += isHan(ch);
  for (float lam : {0.f, 0.2f, 0.3f, 0.4f}) for (float cap : {4.f}) { if (lam == 0 && cap > 4) continue; long err = 0, ok = 0, good = 0, bad = 0;
    for (size_t i = 0; i < cs.size(); i++) { auto& b = cs[i].p; std::vector<int> id; for (auto& w : b) id.push_back(w.id);
      auto ctx = [&](int w, size_t at) { float s = 0; if (w < 0 || mass[size_t(w)] <= 0) return 0.f; for (size_t j = at > 10 ? at - 10 : 0; j < id.size() && j <= at + 10; j++) { if (j + 1 >= at && j <= at + 1) continue; int x = id[j]; if (x < 0 || mass[size_t(x)] <= 0 || x == w) continue; s += std::max(-1.5f, std::min(3.f, S(w, x))); } return std::max(-cap, std::min(cap, s)); };
      if (lam > 0) for (size_t w = 0; w < b.size(); w++) if (sl[i][w].can) { float bs = -1e9f; int bi = id[w]; float c0 = -1e9f; for (auto& a : sl[i][w].alt) { if (a.second < -9.f) continue; float x = a.second + lam * ctx(a.first, w); if (a.first == b[w].id) c0 = x; if (x > bs) { bs = x; bi = a.first; } } if (bs > c0 + 0.1f) id[w] = bi; }
      std::u16string t; for (size_t w = 0; w < b.size(); w++) t += b[w].id >= 0 ? m.word(id[w]) : b[w].text; int e = 0; if (t.size() != cs[i].t.size()) e = 1; else for (size_t q = 0; q < t.size(); q++) e += t[q] != cs[i].t[q]; err += e; ok += e == 0;
      if (lam > 0) { std::u16string o0; for (auto& w : b) o0 += w.text; if (o0 != t && t.size() == cs[i].t.size()) { int g = 0; for (size_t q = 0; q < t.size(); q++) g += (o0[q] == cs[i].t[q]) - (t[q] == cs[i].t[q]); (g < 0 ? good : bad)++; if (show && lam > 0.3f && lam < 0.4f && cap < 5) printf("%s %s → %s | %s\n", g < 0 ? "○" : "✗", toUtf8(o0).c_str(), toUtf8(t).c_str(), toUtf8(cs[i].t).c_str()); } } }
    printf("λ=%.2f cap=%.0f 字%.2f 句%.1f 改對%ld 改錯%ld\n", lam, cap, 100.0 * (tot - err) / tot, 100.0 * ok / cs.size(), good, bad); }
}
