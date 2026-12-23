// 統計「同一句裡相隔較遠的詞」的搭配（例：按到…按鍵），給有同音字的詞做遠距離判斷
// 用法：pairs model out.bin minAbs 斷詞檔...
#include "../engine/model.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <algorithm>
using namespace ss;
int main(int c, char** v) {
  Model m; std::string e; if (!m.open(v[1], &e)) return 1; const int W = m.nWords(); const float A = 1.5f; float mn = float(atof(v[3])); const double NMIN = getenv("NMIN") ? atof(getenv("NMIN")) : 2; const float GAP = getenv("GAP") ? float(atof(getenv("GAP"))) : 99.f;
  std::vector<uint8_t> amb(size_t(W), 0);                  // 有同音詞的內容詞
  { // 節點上有兩個以上的詞
    uint32_t nn = 0; for (int s = 0; s < m.nSyl(); s++) if (m.rootChild(s) >= 0) nn = std::max(nn, uint32_t(m.rootChild(s)));
    std::vector<int> st; for (int s = 0; s < m.nSyl(); s++) if (m.rootChild(s) >= 0) st.push_back(m.rootChild(s));
    while (!st.empty()) { int n = st.back(); st.pop_back(); float top = -99, sec = -99; for (uint32_t i = m.entryBegin(n); i < m.entryEnd(n); i++) { float u = m.uni(m.entryWord(i)) - m.entryCost(i); if (u > top) { sec = top; top = u; } else if (u > sec) sec = u; }
      if (sec > -90) for (uint32_t i = m.entryBegin(n); i < m.entryEnd(n); i++) { float u = m.uni(m.entryWord(i)) - m.entryCost(i); if (u > top - GAP && (u < top || sec > top - GAP)) amb[size_t(m.entryWord(i))] = 1; } for (uint32_t k = m.childBegin(n); k < m.childEnd(n); k++) st.push_back(int(k)); } }
  std::vector<int> cnt(size_t(W), 0); std::vector<std::vector<int>> sent; std::string l; double tot = 0;
  std::vector<std::vector<int>> all; all.reserve(6000000);
  for (int i = 4; i < c; i++) { std::ifstream f(v[i]); while (std::getline(f, l)) { std::vector<int> s; size_t a = 0; while (a < l.size()) { size_t b = l.find(' ', a); if (b == std::string::npos) b = l.size(); if (b > a) { int w = m.findWord(toUtf16(l.substr(a, b - a))); s.push_back(w); if (w >= 0) { cnt[size_t(w)]++; tot++; } } a = b + 1; } if (s.size() > 3) all.push_back(std::move(s)); } fprintf(stderr, "%s %zu\n", v[i], all.size()); }
  auto content = [&](int w) { return w > 10 && cnt[size_t(w)] >= 15 && cnt[size_t(w)] < tot * 0.0012 && isHan(m.wordPtr(w, &c)[0]); };
  std::vector<uint8_t> ok(size_t(W), 0); for (int w = 0; w < W; w++) ok[size_t(w)] = content(w);
  const size_t H = size_t(1) << 28; std::vector<uint64_t> h(H, 0); size_t used = 0; double pairs = 0; const int D = 10;
  std::vector<double> mass(size_t(W), 0);
  for (auto& s : all) for (size_t i = 0; i < s.size(); i++) { int w = s[i]; if (w < 0 || !ok[size_t(w)]) continue;
    for (size_t j = i > size_t(D) ? i - D : 0; j < s.size() && j <= i + D; j++) { if (j + 1 >= i && j <= i + 1) continue; int x = s[j]; if (x < 0 || !ok[size_t(x)] || x == w) continue; mass[size_t(w)]++; pairs++; if (!amb[size_t(w)]) continue;
      uint64_t k = (uint64_t(w) << 20 | uint64_t(x)) + 1; size_t q = (k * 0x9E3779B97F4A7C15ull) >> 36; while (h[q] && (h[q] >> 22) != k) q = (q + 1) & (H - 1); if (!h[q]) { if (used > H * 9 / 10) continue; h[q] = k << 22; used++; } if ((h[q] & 0x3FFFFF) < 0x3FFFFF) h[q]++; } }
  fprintf(stderr, "句 %zu 不同搭配 %zu\n", all.size(), used);
  FILE* o = fopen(v[2], "wb"); size_t n = 0; struct R { uint32_t w, x; float s; };
  for (uint64_t z : h) if (z) { uint64_t k = (z >> 22) - 1; int w = int(k >> 20), x = int(k & 0xFFFFF); double nn = double(z & 0x3FFFFF); if (nn < 2) continue; double ex = mass[size_t(w)] * mass[size_t(x)] / pairs; float s = float(std::log((nn + A) / (ex + A))); const float def = float(std::log(1.7 / (ex + 1.5)));   // 沒存的搭配會用這個預設值
    if (nn < NMIN || s - def < mn) continue; R r{uint32_t(w), uint32_t(x), s}; fwrite(&r, 12, 1, o); n++; }
  fclose(o); FILE* g = fopen((std::string(v[2]) + ".mass").c_str(), "wb"); std::vector<float> f(mass.begin(), mass.end()); f.push_back(float(pairs)); fwrite(f.data(), 4, f.size(), g); fclose(g);
  fprintf(stderr, "輸出 %zu\n", n);
}
