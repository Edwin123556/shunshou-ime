// 模型加上遠距離搭配表，並刪掉貢獻最小的三元項以控制檔案大小
// 用法：addpairs in.dat pairs.bin out.dat 三元刪除比例 [沒有三元後續的二元刪除比例]
#include "../engine/model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
using namespace ss;
int main(int c, char** v) {
  std::ifstream f(v[1], std::ios::binary); std::string d((std::istreambuf_iterator<char>(f)), {}); ModelHeader H; memcpy(&H, d.data(), sizeof H); Model m; std::string e; if (!m.open(v[1], &e)) return 1; const double drop = atof(v[4]);
  auto sec = [&](int k) { return d.data() + H.off[k]; }; const uint32_t *bst = (const uint32_t*)sec(SEC_BSTART), *bk = (const uint32_t*)sec(SEC_BKEY), *tst = (const uint32_t*)sec(SEC_TSTART), *tk = (const uint32_t*)sec(SEC_TKEY); const uint16_t* bb = (const uint16_t*)sec(SEC_BBOW); const float *up = (const float*)sec(SEC_UPROB), *ub = (const float*)sec(SEC_UBOW);
  std::vector<float> g(H.nTri); std::vector<uint32_t> bi1(H.nBi); for (uint32_t a = 0; a < H.nWords; a++) for (uint32_t i = bst[a]; i < bst[a + 1]; i++) bi1[i] = a;
  for (uint32_t i = 0; i < H.nBi; i++) { int b = int(bk[i] >> 14); float bo = float(bb[i]) / 4096.f - 12.f, pb = -float(bk[i] & 16383) / LM_PSCALE, pa = up[bi1[i]];
    for (uint32_t t = tst[i]; t < tst[i + 1]; t++) { int w = int(tk[t] >> 14); float p = -float(tk[t] & 16383) / LM_PSCALE; int bj = m.findBi(b, w); float q = bo + (bj >= 0 ? -float(bk[bj] & 16383) / LM_PSCALE : ub[b] + up[w]); g[t] = float(std::exp(double(pa + pb)) * (std::exp(double(p)) * std::fabs(p - q))); } }
  std::vector<float> s = g; size_t k = size_t(double(s.size()) * drop); float th = -1; if (k) { std::nth_element(s.begin(), s.begin() + long(k), s.end()); th = s[k]; }
  // 二元：後面已沒有三元、而且和「退回單詞機率」差不多的，刪掉幾乎不影響結果
  std::vector<uint8_t> keep(H.nBi, 1); const double drop2 = c > 5 ? atof(v[5]) : 0;
  if (drop2 > 0) {
    std::vector<float> h(H.nBi, 1e9f), z; for (uint32_t i = 0; i < H.nBi; i++) { bool kid = false; for (uint32_t t = tst[i]; t < tst[i + 1] && !kid; t++) kid = g[t] >= th; if (kid) continue; const uint32_t a = bi1[i]; const int w = int(bk[i] >> 14); const float pb = -float(bk[i] & 16383) / LM_PSCALE; h[i] = float(std::exp(double(up[a])) * std::exp(double(pb)) * std::fabs(pb - (ub[a] + up[w]))); z.push_back(h[i]); }
    size_t n = size_t(double(z.size()) * drop2); if (n < z.size()) { std::nth_element(z.begin(), z.begin() + long(n), z.end()); for (uint32_t i = 0; i < H.nBi; i++) keep[i] = h[i] >= z[n]; }
  }
  std::vector<uint32_t> nt, nk, nb, ns; std::vector<uint16_t> nw; { uint32_t i = 0; for (uint32_t a = 0; a < H.nWords; a++) { ns.push_back(uint32_t(nb.size())); for (i = bst[a]; i < bst[a + 1]; i++) { if (!keep[i]) continue; nb.push_back(bk[i]); nw.push_back(bb[i]); nt.push_back(uint32_t(nk.size())); for (uint32_t t = tst[i]; t < tst[i + 1]; t++) if (g[t] >= th) nk.push_back(tk[t]); } } ns.push_back(uint32_t(nb.size())); nt.push_back(uint32_t(nk.size())); }
  struct R { uint32_t w, x; float s; }; std::vector<R> r; { std::ifstream z(v[2], std::ios::binary); R q; while (z.read((char*)&q, 12)) r.push_back(q); } std::sort(r.begin(), r.end(), [](const R& a, const R& b) { return a.w != b.w ? a.w < b.w : a.x < b.x; });
  std::vector<float> ms(H.nWords + 1); { std::ifstream z(std::string(v[2]) + ".mass", std::ios::binary); z.read((char*)ms.data(), long(ms.size() * 4)); }
  std::vector<uint16_t> pm(H.nWords + 2); for (uint32_t w = 0; w < H.nWords; w++) pm[w] = ms[w] > 0 ? uint16_t(1 + std::lround(std::log(double(ms[w])) * 512)) : uint16_t(0); { float t = ms.back(); memcpy(&pm[H.nWords], &t, 4); }
  std::vector<uint32_t> ps(H.nWords + 1), pk; size_t q = 0; for (uint32_t w = 0; w < H.nWords; w++) { ps[w] = uint32_t(pk.size()); for (; q < r.size() && r[q].w == w; q++) pk.push_back(r[q].x << 14 | uint32_t(std::max(0L, std::min(255L, std::lround((r[q].s + 4.f) * 16.f))))); } ps[H.nWords] = uint32_t(pk.size());
  ModelHeader O = H; O.nTri = uint32_t(nk.size()); O.nBi = uint32_t(nb.size()); FILE* o = fopen(v[3], "wb"); fwrite(&O, sizeof O, 1, o);
  auto put = [&](int i, const void* p, size_t n) { long pos = ftell(o); while (pos % 8) { fputc(0, o); pos++; } O.off[i] = uint64_t(pos); O.len[i] = n; fwrite(p, 1, n, o); };
  for (int i = 0; i < 14; i++) { if (i == SEC_TSTART) put(i, nt.data(), nt.size() * 4); else if (i == SEC_TKEY) put(i, nk.data(), nk.size() * 4); else if (i == SEC_BSTART) put(i, ns.data(), ns.size() * 4); else if (i == SEC_BKEY) put(i, nb.data(), nb.size() * 4); else if (i == SEC_BBOW) put(i, nw.data(), nw.size() * 2); else put(i, sec(i), H.len[i]); }
  put(SEC_PMASS, pm.data(), pm.size() * 2); put(SEC_PSTART, ps.data(), ps.size() * 4); put(SEC_PKEY, pk.data(), pk.size() * 4); O.fileSize = uint64_t(ftell(o)); fseek(o, 0, SEEK_SET); fwrite(&O, sizeof O, 1, o); fclose(o);
  fprintf(stderr, "二元 %u→%zu 三元 %u→%zu 搭配 %zu 大小 %.1f MB\n", H.nBi, nb.size(), H.nTri, nk.size(), pk.size(), double(O.fileSize) / 1e6);
}
