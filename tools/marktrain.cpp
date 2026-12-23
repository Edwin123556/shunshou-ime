// 訓練「這一小句是不是問句」的線性模型：marktrain 輸出.h 語料:N...（N＝0 各行獨立、1 沒標點的行尾算陳述句、2 上下行是連續的對話；後面可加 @問句權重@其他權重）
#include "../engine/mark.h"
#include "../engine/zhuyin.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace ss;
struct Ex { std::u16string a, b; uint8_t y, src; bool two, fin; float w; };   // fin＝這一小句是一整句的結尾
static float w1[1 << markf::BITS], g1[1 << markf::BITS], w2[1 << markf::BITS], g2[1 << markf::BITS];
int main(int argc, char** argv) {
  std::vector<Ex> tr, dv, te; std::vector<std::string> names; uint32_t rng = 12345; auto rnd = [&] { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; };
  for (int i = 2; i < argc; i++) {
    std::string f = argv[i]; float wp = 1, wn = 1; { size_t q = f.find('@'); if (q != std::string::npos) { sscanf(f.c_str() + q, "@%f@%f", &wp, &wn); f = f.substr(0, q); } } bool bare = f.back() == '1', cont = f.back() == '2'; std::vector<Ex>* last = nullptr; size_t lastAt = 0; f = f.substr(0, f.size() - 2); names.push_back(f.substr(f.rfind('/') + 1)); std::ifstream in(f); std::string l; long ln = 0;
    while (std::getline(in, l)) {
      uint32_t hv = 2166136261u; for (char c : l) hv = (hv ^ uint8_t(c)) * 16777619u;
      if (l.find("<") != std::string::npos && !cont) continue;
      std::u16string t = toUtf16(l), cur; std::vector<std::pair<std::u16string, int>> c; bool bad = false;
      for (char16_t x : t) { if (x == u'，' || x == u'。' || x == u'；' || x == u'！' || x == u'：') { if (cur.size() >= 1) c.push_back({markf::clean(cur), 0}); cur.clear(); } else if (x == u'？') { if (cur.size() >= 1) c.push_back({markf::clean(cur), 1}); cur.clear(); } else if (isHan(x) || (x > 0x20 && x < 0x7f)) cur += x; else if (x == u'「' || x == u'」' || x == u'『' || x == u'』' || x == u'…' || x == u'—') bad = true; }
      if (bad) { last = nullptr; continue; }
      if (cont && last && !c.empty()) { (*last)[lastAt].two = true; (*last)[lastAt].b = c[0].first; }
      if (bare && cur.size() >= 2) c.push_back({markf::clean(cur), 0});
      auto& to = hv % 50 == 0 ? te : hv % 50 == 1 ? dv : tr;
      for (size_t j = 0; j < c.size(); j++) { Ex e; e.a = c[j].first; e.y = uint8_t(c[j].second); e.src = uint8_t(i - 2); e.w = e.y ? wp : wn; e.two = j + 1 < c.size(); e.fin = !e.two; if (e.two) e.b = c[j + 1].first; to.push_back(e); }
      last = c.empty() ? nullptr : &to; lastAt = to.size() - 1; ln++;
    }
    fprintf(stderr, "%s %ld 行\n", f.c_str(), ln);
  }
  long pos = 0; for (auto& e : tr) pos += e.y; fprintf(stderr, "訓練 %zu 小句，問句 %.1f%%；開發 %zu；測試 %zu\n", tr.size(), 100.0 * double(pos) / double(tr.size()), dv.size(), te.size());
  double loss = 0; size_t nl = 0; std::vector<uint32_t> ix; const float LR = getenv("LR") ? float(atof(getenv("LR"))) : 0.3f, L2 = getenv("L2") ? float(atof(getenv("L2"))) : 0.f; const int EP = getenv("EP") ? atoi(getenv("EP")) : 5;
  auto step = [&](float* w, float* g, float y, float lr, float wt) { float z = 0; for (uint32_t k : ix) z += w[k]; float p = 1 / (1 + std::exp(-z)), d = (p - y) * wt; loss += double(y > 0 ? std::log1p(std::exp(-z)) : std::log1p(std::exp(z))); nl++; for (uint32_t k : ix) { float q = d + L2 * w[k]; g[k] += q * q; w[k] -= lr * q / std::sqrt(g[k] + 1e-3f); } };
  for (int ep = 0; ep < EP; ep++) {
    for (size_t i = tr.size() - 1; i > 0; i--) std::swap(tr[i], tr[rnd() % (i + 1)]);
    const float lr = LR / std::sqrt(float(1 + ep));
    loss = 0; nl = 0;
    for (auto& e : tr) { if (e.fin) { ix.clear(); markf::feats(e.a, [&](uint32_t k) { ix.push_back(k); }); step(w1, g1, e.y, lr, e.w); } if (e.two) { ix.clear(); markf::feats2(e.a, e.b, [&](uint32_t k) { ix.push_back(k); }); step(w2, g2, e.y, lr, e.w); } }
    fprintf(stderr, "第 %d 輪 平均損失 %.4f\n", ep + 1, loss / double(nl));
  }
  // 量化成 8 位元
  float mx = 0; for (int i = 0; i < 1 << markf::BITS; i++) mx = std::max({mx, std::fabs(w1[i]), std::fabs(w2[i])}); const float sc = std::min(6.f, mx) / 127.f;
  auto q = [&](float v) { return int(std::lround(std::max(-127.f, std::min(127.f, v / sc)))); };
  FILE* o = fopen(argv[1], "w"); fprintf(o, "// 自動產生：tools/marktrain\nstatic const float MARK_SCALE = %.8ff;\n", double(sc));
  for (int m = 0; m < 2; m++) { fprintf(o, "static const signed char MARK_W%d[%d] = {", m + 1, 1 << markf::BITS); for (int i = 0; i < 1 << markf::BITS; i++) fprintf(o, "%s%d", i ? (i % 64 ? "," : ",\n") : "", q(m ? w2[i] : w1[i])); fprintf(o, "};\n"); }
  fclose(o);
  auto s1 = [&](const Ex& e) { float z = 0; markf::feats(e.a, [&](uint32_t k) { z += float(q(w1[k])) * sc; }); return z; };
  auto s2 = [&](const Ex& e) { float z = 0; markf::feats2(e.a, e.b, [&](uint32_t k) { z += float(q(w2[k])) * sc; }); return z; };
  for (size_t s = 0; s < names.size(); s++) { long P = 0, tp = 0, fp = 0; for (auto& e : dv) if (e.src == s && e.fin) { P += e.y; int q = markf::cue(e.a); if (q == 1 || q == 2) (e.y ? tp : fp)++; } if (P) printf("［對照：只用規則，句尾］ %s 抓到%.0f%% 正確%.0f%%\n", names[s].c_str(), 100.0 * double(tp) / double(P), 100.0 * double(tp) / double(tp + fp)); }
  for (int m = 0; m < 2; m++) for (size_t s = 0; s < names.size(); s++) {
    std::vector<std::pair<float, int>> v; long P = 0; for (auto& e : dv) if (e.src == s && (m ? e.two : e.fin)) { v.push_back({m ? s2(e) : s1(e), e.y}); P += e.y; } if (!P) continue;
    printf("%s %s 問句 %ld/%zu：", m ? "［看得到下一小句］" : "［當成句尾］", names[s].c_str(), P, v.size());
    for (float th : {-1.5f, -1.f, -0.5f, 0.f, 0.5f, 1.f}) { long tp = 0, fp = 0; for (auto& x : v) if (x.first > th) (x.second ? tp : fp)++; printf(" 門檻%.1f 抓到%.0f%% 正確%.0f%%｜", double(th), 100.0 * double(tp) / double(P), 100.0 * double(tp) / double(tp + fp)); } printf("\n");
  }
}
