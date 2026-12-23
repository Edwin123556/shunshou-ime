#include "decoder.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ss {
Tuning& tune() { static Tuning t; return t; }
static const float INF = 1e9f;

Decoder::Decoder(const Model& m, UserModel* u) : m_(m), u_(u) {
  static std::unordered_map<const Model*, std::weak_ptr<Shared>> reg; sh_ = reg[&m].lock(); if (!sh_) { sh_ = std::make_shared<Shared>(); reg[&m] = sh_; }
  exists_.assign(22 * 4 * 14, 0);
  for (int s = 0; s < m.nSyl(); s++) { Syl y = sylDecode(m.sylCodeAt(s)); exists_[size_t((y.i * 4 + y.m) * 14 + y.f)] = 1; }
  // 不主動預測（仍可正常打出）
  static const char16_t* B[] = {u"幹", u"他媽", u"他媽的", u"媽的", u"靠北", u"靠杯", u"白痴", u"白癡", u"智障", u"屁", u"屎", u"吃屎", u"賤", u"賤人", u"婊子", u"妓女", u"嫖", u"雞巴", u"機掰", u"垃圾",
    u"去死", u"該死", u"死", u"殺", u"強姦", u"自殺", u"支那", u"廢物", u"腦殘", u"王八", u"王八蛋", u"混蛋", u"低能", u"低能兒", u"噁心", u"操", u"屌", u"懶叫", u"奶子", u"性交", u"做愛", u"肥宅", u"台女", u"母豬", u"破麻", u"綠吱", u"柯糞", u"蔡英文", u"民進黨", u"國民黨", u"共產黨", u"中國", u"馬英九", u"柯文哲", u"韓國瑜", u"賴清德"};
  for (auto* p : B) blocked_[p] = 1;
}

bool Decoder::blocked(const std::u16string& w) const { return blocked_.count(w) > 0; }

int Decoder::spaceBucket() const { return opt_.spaceTone < 3.f ? 0 : opt_.spaceTone < 5.5f ? 1 : 2; }


const Decoder::Pat& Decoder::pattern(int i, int m, int f, int tone, int spaceB) const {
  int fz = (opt_.fuzzyTone ? 1 : 0) | (opt_.fuzzyEn ? 2 : 0) | (opt_.fuzzyZh ? 4 : 0);
  int key = ((((i * 4 + m) * 14 + f) * 8 + tone) * 4 + spaceB) * 8 + fz;
  auto it = sh_->pats.find(key);
  if (it != sh_->pats.end()) return it->second;
  Pat& p = sh_->pats[key];
  const int n = m_.nSyl();
  p.cost.assign(size_t(n), INF); p.fuzzy.assign(size_t(n), 0);
  auto ex = [&](int a, int b, int c) { return exists_[size_t((a * 4 + b) * 14 + c)] != 0; };
  const bool exactExists = ex(i, m, f);
  static const float SP[3] = {2.0f, 4.0f, 6.5f};
  for (int s = 0; s < n; s++) {
    Syl y = sylDecode(m_.sylCodeAt(s));
    float c = 0; int fuzz = 0;
    // 聲母
    if (y.i != i) {
      bool ok = false;
      if (opt_.fuzzyZh && i && y.i) { int a = std::min(i, int(y.i)), b = std::max(i, int(y.i)); if ((a == 15 && b == 19) || (a == 16 && b == 20) || (a == 17 && b == 21)) ok = true; }
      if (!ok) continue;
      c += tune().c_fz_zh; fuzz++;
    }
    // 介音、韻母
    if (y.m != m || y.f != f) {
      if (m && y.m != m) continue;
      if (f && y.f != f) {
        if (opt_.fuzzyEn && ((f == 10 && y.f == 12) || (f == 12 && y.f == 10)) && (y.m == m)) { c += tune().c_fz_en; fuzz++; }
        else continue;
      } else {
        bool noF = (!f && y.f), noM = (!m && y.m);
        if (f) { if (noM) c += exactExists ? tune().c_skip_med : tune().c_skip_med_free; }
        else if (noF || noM) {
          if (m) c += exactExists ? tune().c_abbr_med : tune().c_abbr_med_free;
          else c += exactExists ? tune().c_abbr_syllabic : 0.f;
        }
        if (tone && exactExists && (noF || noM)) c += tune().c_toned_abbr;
      }
    }
    // 聲調：0=未打 1=空白 2..5=明確
    if (tone >= 2) {
      if (y.t != tone) {
        if (!opt_.fuzzyTone) continue;
        c += (y.t == 5 || tone == 5) ? tune().c_fz_neutral : tune().c_fz_tone; fuzz++;
      }
    } else if (tone == 1 && y.t != 1) {
      if (exactExists || f) { c += SP[spaceB]; if (spaceB == 2) fuzz++; }
    }
    if (fuzz > 1) continue;
    p.cost[size_t(s)] = c; p.fuzzy[size_t(s)] = uint8_t(fuzz);
  }
  for (int s = 0; s < n; s++) {
    if (p.cost[size_t(s)] >= INF) continue;
    int nd = m_.rootChild(s);
    if (nd < 0) continue;
    p.roots.push_back({nd, p.cost[size_t(s)]});
    if (p.fuzzy[size_t(s)]) continue;
    for (uint32_t e = m_.entryBegin(nd); e < m_.entryEnd(nd); e++) {
      int w = m_.entryWord(e);
      if (m_.wordLen(w) == 1) p.chars.push_back({w, p.cost[size_t(s)] + m_.entryCost(e)});
    }
  }
  std::sort(p.chars.begin(), p.chars.end(), [&](auto& a, auto& b) { return m_.uni(a.first) - a.second > m_.uni(b.first) - b.second; });
  { // 同一字多讀音只留最佳
    std::unordered_map<int, int> seen; size_t k = 0;
    for (auto& x : p.chars) if (!seen[x.first]++) p.chars[k++] = x;
    p.chars.resize(k);
  }
  return p;
}

// ---- 按錯鍵 ----
static inline bool codeTone(uint8_t c) { return (c >> 5) == K_TONE || (c >> 5) == K_END; }
static bool soundAlike(uint8_t a, uint8_t b) {
  if ((a >> 5) != (b >> 5)) return false;
  int x = std::min(a & 31, b & 31), y = std::max(a & 31, b & 31);
  if ((a >> 5) == K_INI) return (x == 15 && y == 19) || (x == 16 && y == 20) || (x == 17 && y == 21) || (x == 8 && y == 18) || (x == 7 && y == 8);
  return (a >> 5) == K_FIN && x == 9 && y == 11;
}
// 實際按的 t 與正確的 c 恰好差一個動作時的代價
static float oneEdit(const uint8_t* t, int n, const uint8_t* c, int m, Layout lay) {
  const Tuning& T = tune(); float b = INF;
  if (n == m) {
    int d = -1, l = -1, nd = 0; for (int j = 0; j < n; j++) if (t[j] != c[j]) { if (!nd++) d = j; l = j; }
    if (nd == 1) { if (!(codeTone(t[d]) && codeTone(c[d])) && nearKeys(lay, t[d], c[d])) b = T.t_sub; if (soundAlike(t[d], c[d])) b = std::min(b, T.t_sound); }
    else if (nd == 2 && l == d + 1 && t[d] == c[l] && t[l] == c[d]) b = T.t_trans;
    else if (nd >= 2) { bool same = true; for (int j = 0; j < n && same; j++) { int a = 0; for (int q = 0; q < n; q++) a += (t[q] == t[j]) - (c[q] == t[j]); same = a == 0; } if (same) b = T.t_perm; }
  } else if (n == m - 1) {
    int j = 0; while (j < n && t[j] == c[j]) j++;
    bool ok = true; for (int q = j; q < n; q++) if (t[q] != c[q + 1]) ok = false;
    if (ok && !codeTone(c[j])) b = T.t_omit;
  } else if (n == m + 1) {
    for (int j = 0; j < n; j++) {
      bool ok = true; for (int q = 0; q < m && ok; q++) ok = t[q < j ? q : q + 1] == c[q];
      if (!ok) continue;
      float x = T.t_far;
      if ((j > 0 && t[j - 1] == t[j]) || (j + 1 < n && t[j + 1] == t[j])) x = T.t_dup;
      else if ((j > 0 && nearKeys(lay, t[j], t[j - 1])) || (j + 1 < n && nearKeys(lay, t[j], t[j + 1]))) x = T.t_ins;
      if (x > T.t_over && j + 1 < n && !codeTone(t[j]) && (t[j] >> 5) == (t[j + 1] >> 5) && t[j] != t[j + 1]) x = T.t_over;
      b = std::min(b, x);
    }
  }
  return b;
}

const Decoder::Pat& Decoder::typoPattern(const Key* k, int n, Layout lay) const {
  uint64_t key = 2 + uint64_t(lay); uint8_t t[6] = {0}; bool toned = false;
  for (int j = 0; j < n; j++) { t[j] = keyCode(k[j]); toned = toned || codeTone(t[j]); key = key << 8 | t[j]; }
  auto it = sh_->tpats.find(key); if (it != sh_->tpats.end()) return it->second;
  Pat& p = sh_->tpats[key]; const int ns = m_.nSyl();
  if (sh_->canon.empty()) {            // 每個音節的正確打法：[長度, 聲母, 介音, 韻母, 聲調鍵]
    sh_->canon.assign(size_t(ns) * 6, 0);
    for (int s = 0; s < ns; s++) { Syl y = sylDecode(m_.sylCodeAt(s)); uint8_t* c = &sh_->canon[size_t(s) * 6]; int q = 1; if (y.i) c[q++] = uint8_t(K_INI << 5 | y.i); if (y.m) c[q++] = uint8_t(K_MED << 5 | y.m); if (y.f) c[q++] = uint8_t(K_FIN << 5 | y.f); c[0] = uint8_t(q - 1); c[q] = y.t == 1 ? uint8_t(K_END << 5) : uint8_t(K_TONE << 5 | y.t); }
  }
  int v[4] = {0, 0, 0, 0}, cls = 0; bool reg = true; for (int j = 0; j < n; j++) { int c = t[j] >> 5; if (codeTone(t[j])) { if (j != n - 1) reg = false; } else { if (c <= cls) reg = false; cls = c; v[c] = t[j] & 31; } }
  uint8_t u[6]; bool alt = false;       // 每類至多一個符號但順序不對：另外用排好的順序比對
  if (!reg) { int cnt[8] = {0}; alt = true; for (int j = 0; j < n; j++) { if (codeTone(t[j])) { if (j != n - 1) alt = false; } else if (cnt[t[j] >> 5]++) alt = false; } if (alt) { memcpy(u, t, size_t(n)); std::stable_sort(u, u + n - (toned ? 1 : 0), [](uint8_t a, uint8_t b) { return (a >> 5) < (b >> 5); }); } }
  const bool valid = reg && exists_[size_t((v[1] * 4 + v[2]) * 14 + v[3])] != 0;
  bool any = false; std::vector<std::pair<int, float>> hit;
  for (int s = 0; s < ns; s++) {
    const uint8_t* c = &sh_->canon[size_t(s) * 6]; const int m = c[0]; if (m < 1 || n < m - 1 || n > m + 3) continue;
    float x = oneEdit(t, n, c + 1, m + 1, lay);
    if (alt && toned) x = std::min(x, oneEdit(u, n, c + 1, m + 1, lay) + 0.5f);
    if (!toned) {                      // 沒打聲調：只看符號；含聲調的比對只留「聲調鍵按成別的鍵」
      if (!(n == m + 1 && memcmp(t, c + 1, size_t(m)) == 0)) x = INF;
      bool same = n == m && memcmp(t, c + 1, size_t(m)) == 0; if (!same) { x = std::min(x, oneEdit(t, n, c + 1, m, lay)); if (alt) x = std::min(x, oneEdit(u, n, c + 1, m, lay) + 0.5f); } else x = INF;
    }
    // 按聲調時碰到旁邊的鍵，句尾又按了空白（例：ㄨˋㄓ␣ 其實是 ㄨˋ）
    if (n == m + 3 && codeTone(t[m]) && t[n - 1] == uint8_t(K_END << 5) && t[m] != t[n - 1] && (t[m + 1] == uint8_t(K_INI << 5 | 15) || t[m + 1] == uint8_t(K_INI << 5 | 5)) && nearKeys(lay, t[m], t[m + 1]) && !memcmp(t, c + 1, size_t(m) + 1)) x = std::min(x, tune().t_stray);
    if (x < INF) { hit.push_back({s, x + (valid ? tune().t_valid : 0.f) + (toned ? 0.f : tune().t_untoned)}); any = true; }
  }
  if (!any) return p;
  p.cost.assign(size_t(ns), INF); p.fuzzy.assign(size_t(ns), 1);
  for (auto& h : hit) {
    p.cost[size_t(h.first)] = h.second; int nd = m_.rootChild(h.first); if (nd < 0) continue;
    p.roots.push_back({nd, h.second});
    for (uint32_t e = m_.entryBegin(nd); e < m_.entryEnd(nd); e++) { int w = m_.entryWord(e); if (m_.wordLen(w) == 1 && m_.uni(w) >= tune().t_uni) p.chars.push_back({w, h.second + m_.entryCost(e) + tune().t_single}); }
  }
  std::sort(p.chars.begin(), p.chars.end(), [&](auto& a, auto& b) { return m_.uni(a.first) - a.second > m_.uni(b.first) - b.second; });
  { std::unordered_map<int, int> seen; size_t q = 0; for (auto& x : p.chars) if (!seen[x.first]++) p.chars[q++] = x; p.chars.resize(std::min(q, size_t(40))); }
  return p;
}

bool Decoder::typoSpan(const std::vector<Key>& k, int s, int e) const {
  if (s < 0 || e > int(k.size()) || e - s < 2 || e - s > 6) return false;
  int sym = 0; for (int j = s; j < e; j++) { if (k[size_t(j)].t == K_LIT) return false; if (k[size_t(j)].sym()) sym++; if (j > s && k[size_t(j)].brk && k[size_t(j - 1)].sym()) return false; }
  if (!sym || !k[size_t(s)].sym()) return false;
  return !(e < int(k.size()) && k[size_t(e)].toneEnd());      // 後面緊接聲調時必須一起算
}
float Decoder::typoCost(const std::vector<Key>& k, int s, int e, char16_t c, Layout lay, int* syl) const {
  if (!typoSpan(k, s, e)) return 99.f;
  auto* rd = m_.readings(c); if (!rd) return 99.f;
  const Pat& p = typoPattern(&k[size_t(s)], e - s, lay); if (p.cost.empty()) return 99.f;
  float b = 99.f; for (auto& r : *rd) { float x = p.cost[r.syl] >= INF ? 99.f : p.cost[r.syl] + 0.2f * r.cost; if (x < b) { b = x; if (syl) *syl = r.syl; } }
  return b;
}
bool Decoder::regular(const std::vector<Key>& k, int s, int e) {
  int seen = 0; for (int j = s; j < e; j++) { const Key& q = k[size_t(j)]; if (q.toneEnd()) return j == e - 1 && j > s; if (!q.sym() || (seen >> q.t & 1)) return false; seen |= 1 << q.t; } return seen != 0;
}
bool Decoder::ordered(const std::vector<Key>& k, int s, int e) {
  int cls = 0; for (int j = s; j < e; j++) { const Key& q = k[size_t(j)]; if (!q.sym()) return q.toneEnd() && j == e - 1; if (q.t <= cls) return false; cls = q.t; } return true;
}
bool Decoder::align(const std::vector<Key>& k, const std::u16string& t, Layout lay, std::vector<std::pair<int, int>>* span, int* typos) const {
  const int n = int(k.size()), m = int(t.size()); if (!n || !m || m > n) return false;
  struct N { float c = 1e9f; int prev = -1; uint8_t ty = 0; }; std::vector<std::vector<N>> d(size_t(m) + 1, std::vector<N>(size_t(n) + 1)); d[0][0].c = 0;
  for (int i = 0; i < m; i++) for (int p = 0; p < n; p++) {
    const N& a = d[size_t(i)][size_t(p)]; if (a.c >= 1e8f || n - p < m - i) continue; const char16_t c = t[size_t(i)];
    auto go = [&](int e, float x, int ty) { N& z = d[size_t(i) + 1][size_t(e)]; if (a.c + x < z.c) { z.c = a.c + x; z.prev = p; z.ty = uint8_t(ty); } };
    if (k[size_t(p)].t == K_LIT) { if (k[size_t(p)].ch == c || (isMark(c) && isMark(k[size_t(p)].ch))) go(p + 1, 0, 0); continue; }
    if (!isHan(c) || !k[size_t(p)].sym()) continue;
    for (int e : unitEnds(k, p)) { float x = matchCost(k, p, e, c, true); if (x < 7.2f) go(e, x, 0); }
    for (int e = p + 2; e <= n && e <= p + 5; e++) { float x = typoCost(k, p, e, c, lay); if (x < 20.f) go(e, x, 1); }
  }
  if (d[size_t(m)][size_t(n)].c >= 1e8f) return false;
  span->assign(size_t(m), {0, 0}); *typos = 0;
  for (int i = m, p = n; i > 0; i--) { const N& z = d[size_t(i)][size_t(p)]; (*span)[size_t(i) - 1] = {z.prev, p}; *typos += z.ty; p = z.prev; }
  return true;
}
void Decoder::rerankOne(std::vector<Word>& path, size_t i, const LmState& st, const std::vector<int>& cx) const {
  Word& w = path[i]; std::vector<Word> right(path.begin() + long(i) + 1, path.begin() + long(std::min(path.size(), i + 3)));
  std::vector<Candidate> cc = candidates(w.s, w.e, st, right); if (cc.size() < 2) return;
  auto far = [&](int id) { if (!m_.pairWord(id)) return 0.f; float s = 0; for (int x : cx) s += std::max(-1.5f, std::min(3.f, m_.pair(id, x))); return std::max(-4.f, std::min(4.f, s)); };
  float cs = -1e9f, base = 0; for (auto& c : cc) if (c.id == w.id) { cs = c.score; base = c.cost; } if (cs < -1e8f) return;
  const float cur = cs + tune().pair * far(w.id); float bs = cur + 0.1f; const Candidate* b = nullptr;
  for (auto& c : cc) { if (c.id == w.id || c.id < 0 || c.text.size() != w.text.size() || c.score < cs - 3.f || c.cost > base + 2.f) continue; float x = c.score + tune().pair * far(c.id); if (x > bs) { bs = x; b = &c; } }
  if (b) { w.id = b->id; w.text = b->text; w.ends = b->ends; }
}
float Decoder::margin() const {
  if (keys_.empty() || beam_.empty()) return 99.f;
  const auto& b = beam_[keys_.size()]; if (b.size() < 2) return 99.f;
  auto text = [&](int i) { std::u16string t; for (auto& w : trace(int(keys_.size()), i)) t += w.text; return t; };
  std::u16string a = text(0); for (size_t i = 1; i < b.size() && i < 8; i++) if (text(int(i)) != a) return b[0].s - b[i].s;
  return 99.f;
}
std::vector<int> Decoder::charsOf(int syl) const {
  std::vector<std::pair<float, int>> v; int nd = syl >= 0 && syl < m_.nSyl() ? m_.rootChild(syl) : -1; std::vector<int> o; if (nd < 0) return o;
  for (uint32_t e = m_.entryBegin(nd); e < m_.entryEnd(nd); e++) { int w = m_.entryWord(e); if (m_.wordLen(w) == 1) v.push_back({m_.uni(w) - m_.entryCost(e), w}); }
  std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; }); for (auto& x : v) o.push_back(x.second); return o;
}

std::vector<int> Decoder::unitEnds(const std::vector<Key>& k, int i) const {
  std::vector<Unit> u; units(k, i, u); std::vector<int> o; for (auto& x : u) if (!x.typo && std::find(o.begin(), o.end(), x.e) == o.end()) o.push_back(x.e); std::sort(o.begin(), o.end(), [](int a, int b) { return a > b; }); return o;
}

void Decoder::units(const std::vector<Key>& k, int i, std::vector<Unit>& out) const {
  out.clear();
  const int n = int(k.size());
  int cls = 0, v[4] = {0, 0, 0, 0}, j = i;
  int stop[3], sv[3][4], ns = 0;
  while (j < n && k[size_t(j)].sym() && k[size_t(j)].t > cls && !(j > i && k[size_t(j)].brk)) {
    cls = k[size_t(j)].t; v[cls] = k[size_t(j)].v; j++;
    stop[ns] = j; memcpy(sv[ns], v, sizeof v); ns++;
  }
  if (!ns) return;
  const int mx = j;
  const bool toned = mx < n && k[size_t(mx)].toneEnd();
  for (int q = ns - 1; q >= 0; q--) {
    int e = stop[q], tone = 0;
    if (e == mx && toned) { tone = k[size_t(e)].t == K_END ? 1 : k[size_t(e)].v; e++; }
    float c = q == ns - 1 ? 0.f : (toned ? tune().c_split_toned : tune().c_split);
    if (!tone && opt_.noTone > 0 && e < n) c += opt_.noTone;
    out.push_back({e, &pattern(sv[q][1], sv[q][2], sv[q][3], tone, spaceBucket()), c, false});
  }
  // 不照順序打的同一個音節（例：ㄧㄒㄡ＝ㄒㄧㄡ）
  for (int e = i + 2; e <= n && e <= i + 4; e++) {
    const Key& z = k[size_t(e - 1)]; if (z.t == K_LIT || (z.sym() && z.brk) || !regular(k, i, e)) break;
    if (ordered(k, i, e)) { if (z.toneEnd()) break; continue; }
    if (e < n && k[size_t(e)].toneEnd()) continue;                  // 聲調要一起算
    int w[4] = {0, 0, 0, 0}, tone = 0; for (int x = i; x < e; x++) { const Key& q = k[size_t(x)]; if (q.sym()) w[q.t] = q.v; else tone = q.t == K_END ? 1 : q.v; }
    const Pat& p = pattern(w[1], w[2], w[3], tone, spaceBucket()); if (p.roots.empty()) continue;
    float c = opt_.order; if (!tone && e < n) c += opt_.noTone + tune().c_split;
    out.push_back({e, &p, c, false});
    if (tone) break;
  }
  if (!opt_.typo || std::find(opt_.keep.begin(), opt_.keep.end(), i) != opt_.keep.end()) return;
  for (int e = i + 2; e <= n && e <= i + 6 && e <= opt_.typoEnd; e++) {
    // 「聲調＋旁邊的鍵＋空白」只在句尾才當成誤觸，句中多半是真的字（不知、一隻）
    if (e - i >= 4 && k[size_t(e - 1)].t == K_END && k[size_t(e - 3)].toneEnd() && e < n && k[size_t(e)].t != K_LIT) continue;
    if (!typoSpan(k, i, e)) { if (k[size_t(e - 1)].t == K_LIT) break; continue; }
    const Pat& p = typoPattern(&k[size_t(i)], e - i, opt_.layout); if (p.cost.empty()) continue;
    bool cut = e < n && k[size_t(e)].sym() && !k[size_t(e)].brk && k[size_t(e - 1)].sym() && k[size_t(e)].t > k[size_t(e - 1)].t;
    out.push_back({e, &p, cut ? tune().c_split : 0.f, true});
  }
}

float Decoder::lmScore(const LmState& st, int w, LmState* ns) const {
  if (w >= m_.nWords()) {
    if (ns) { ns->w1 = w; ns->bi = -1; }
    float lm = u_ ? u_->extraUni(w - m_.nWords()) : -14.f;
    return u_ ? u_->boosted(u_->wordHash(st.w1), u_->wordHash(w), lm) : lm;
  }
  float lm = m_.score(st, w, ns);
  if (u_ && u_->touched(w)) lm = u_->boosted(u_->wordHash(st.w1), u_->wordHash(w), lm);
  return lm;
}

int Decoder::litWord(char16_t c) const {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return W_ENG;
  if (c >= '0' && c <= '9') return W_NUM;
  if (c == ' ' || c == u'　') c = u'，';
  if (c == u'『') c = u'「';
  if (c == u'』') c = u'」';
  int w = m_.charWord(c);
  return w >= 0 && !isHan(c) ? w : W_UNK;
}

bool Decoder::pinOk(int s, const uint8_t* ends, int nu, const char16_t* txt, float* bonus) const {
  if (pins_.empty()) return true;
  int a = s;
  for (int q = 0; q < nu; q++) {
    int b = s + ends[q];
    int pi = pinAt_[size_t(a)];
    bool crosses = pinIn_[size_t(a)] != 0;
    if (pi >= 0) {
      const Pin& p = pins_[size_t(pi)];
      if (p.e == b && p.c == txt[q]) { if (!p.hard) *bonus += p.w; }
      else if (p.hard) return false;
    } else if (crosses) {
      for (const Pin& p : pins_) if (p.hard && p.s < a && a < p.e) return false;
    }
    if (pi < 0 || pins_[size_t(pi)].e != b)
      for (int x = a + 1; x < b; x++) { int y = pinAt_[size_t(x)]; if (y >= 0 && pins_[size_t(y)].hard) return false; }
    a = b;
  }
  return true;
}

// 走訪從 start 開始所有符合的詞；emit(endKey, isUser, nodeOrWords, cost, nu, ends)
template <class F> void Decoder::walk(const std::vector<Key>& keys, int start, F emit) const {
  struct Fr { int pos, node, unode; float cost; int nu; int fz; };
  const int n = int(keys.size());
  uint8_t ends[12];
  std::vector<Unit> us[12];
  const std::vector<UserModel::UNode>* ut = u_ && u_->nExtra() ? &u_->trie() : nullptr;
  auto rec = [&](auto&& self, int pos, int node, int un, float cost, int nu, int fz) -> void {
    if (nu >= 11 || pos >= n || pos - start > 250) return;
    units(keys, pos, us[nu]);
    for (size_t q = 0; q < us[nu].size(); q++) {
      const Unit u = us[nu][q];
      if (u.typo && (fz + 1 > (nu >= 2 ? 2 : 1) || nu > 4)) continue;
      ends[nu] = uint8_t(u.e - start);
      if (node >= 0) {
        if (nu == 0) {
          for (auto& r : u.p->roots) {
            int f2 = u.p->fuzzy[m_.nodeSyl(r.first)];
            emit(u.e, false, r.first, cost + u.cost + r.second, 1, ends, f2);
            if (m_.childBegin(r.first) < m_.childEnd(r.first)) self(self, u.e, r.first, -1, cost + u.cost + r.second, 1, f2);
          }
        } else {
          for (uint32_t c = m_.childBegin(node); c < m_.childEnd(node); c++) {
            float pc = u.p->cost[m_.nodeSyl(int(c))];
            if (pc >= INF) continue;
            int f2 = fz + u.p->fuzzy[m_.nodeSyl(int(c))];
            if (f2 > (nu >= 2 ? 2 : 1)) continue;
            emit(u.e, false, int(c), cost + u.cost + pc, nu + 1, ends, f2);
            if (m_.childBegin(int(c)) < m_.childEnd(int(c))) self(self, u.e, int(c), -1, cost + u.cost + pc, nu + 1, f2);
          }
        }
      }
      if (un >= 0 && ut) {
        for (auto& ch : (*ut)[size_t(un)].ch) {
          float pc = u.p->cost[ch.first];
          if (pc >= INF) continue;
          int f2 = fz + u.p->fuzzy[ch.first];
          if (f2 > 1) continue;
          if (!(*ut)[size_t(ch.second)].words.empty()) emit(u.e, true, ch.second, cost + u.cost + pc, nu + 1, ends, f2);
          if (!(*ut)[size_t(ch.second)].ch.empty()) self(self, u.e, -1, ch.second, cost + u.cost + pc, nu + 1, f2);
        }
      }
    }
  };
  rec(rec, start, 0, ut ? 0 : -1, 0.f, 0, 0);
}

void Decoder::finalize(int j) {
  auto& b = beam_[size_t(j)];
  if (done_[size_t(j)]) return;
  done_[size_t(j)] = 1;
  if (b.size() <= 1) return;
  std::sort(b.begin(), b.end(), [](const Hyp& x, const Hyp& y) { return x.s > y.s; });
  size_t k = 0;
  for (size_t i = 0; i < b.size() && int(k) < opt_.beam; i++) {
    bool dup = false;
    for (size_t q = 0; q < k; q++) if (b[q].word == b[i].word && b[q].bi == b[i].bi) { dup = true; break; }
    if (!dup) { if (k != i) b[k] = b[i]; k++; }
    if (b[i].s < b[0].s - 16.f) break;
  }
  std::vector<Hyp>(b.begin(), b.begin() + long(k)).swap(b);
}

void Decoder::expand(int i, int minEnd) {
  finalize(i);
  auto& from = beam_[size_t(i)];
  if (from.empty()) return;
  const int n = int(keys_.size());
  const Key& k0 = keys_[size_t(i)];
  auto push = [&](int hi, int j, int word, float sc, int bi, uint8_t nu, const uint8_t* ends) {
    Hyp h; h.s = sc; h.prev = hi; h.word = word; h.bi = bi; h.from = i; h.nu = nu; memcpy(h.ends, ends, nu); beam_[size_t(j)].push_back(h);
  };
  if (k0.t == K_LIT || k0.toneEnd()) {
    if (i + 1 < minEnd) return;
    uint8_t e1 = 1;
    for (size_t q = 0; q < from.size(); q++) {
      LmState st{from[q].word >= 0 ? from[q].word : W_UNK, from[q].bi}, ns;
      if (from[q].word <= -1000) st.w1 = -(from[q].word + 1000);
      if (k0.t != K_LIT) { push(int(q), i + 1, -1000 - W_UNK, from[q].s, -1, 1, &e1); continue; }
      int lw = litWord(k0.ch);
      if ((lw == W_ENG || lw == W_NUM) && st.w1 == lw) ns = st;
      else m_.score(st, lw, &ns);
      push(int(q), i + 1, -1000 - lw, from[q].s, ns.bi, 1, &e1);   // 字面：以負編號記錄語言模型詞
    }
    return;
  }
  // 收集邊
  std::vector<std::vector<Edge>>& eg = sh_->eg;
  if (int(eg.size()) < n + 1) eg.resize(size_t(n) + 1);
  std::vector<int> used;
  auto add = [&](int j, int w, float c, int nu, const uint8_t* ends) {
    if (j < minEnd) return;
    if (eg[size_t(j)].empty()) used.push_back(j);
    Edge e; e.word = w; e.cost = c; e.nu = uint8_t(nu); memcpy(e.ends, ends, size_t(nu)); eg[size_t(j)].push_back(e);
  };
  std::vector<Unit> us; units(keys_, i, us);
  for (auto& u : us) {       // 單字（按錯鍵的只考慮常用字）
    uint8_t e1 = uint8_t(u.e - i);
    int lim = 0;
    bool pinned = !pins_.empty() && pinAt_[size_t(i)] >= 0;
    for (auto& c : u.p->chars) {
      if (!pinned && lim++ >= 64) break;
      add(u.e, c.first, c.second + u.cost, 1, &e1);
    }
    if (u.p->chars.empty() && !u.typo) add(u.e, -2, tune().c_raw + u.cost, 1, &e1);
  }
  walk(keys_, i, [&](int j, bool usr, int node, float cost, int nu, const uint8_t* ends, int) {
    if (nu < 2 || j < minEnd) return;
    if (usr) { for (int k : u_->trie()[size_t(node)].words) if (u_->extraAlive(k)) add(j, m_.nWords() + k, cost, nu, ends); return; }
    for (uint32_t e = m_.entryBegin(node); e < m_.entryEnd(node); e++) add(j, m_.entryWord(e), cost + m_.entryCost(e), nu, ends);
  });
  if (!pins_.empty() && pinAt_[size_t(i)] >= 0) {     // 指定字未必在詞庫讀音內（例如 AI 更正打錯的音）
    const Pin& p = pins_[size_t(pinAt_[size_t(i)])];
    int w = m_.charWord(p.c);
    uint8_t e1 = uint8_t(p.e - i);
    if (p.e <= n) add(p.e, w >= 0 ? w : -3, p.hard ? 0.f : 3.f, 1, &e1);
  }
  for (int j : used) {
    auto& E = eg[size_t(j)];
    auto key = [&](const Edge& e) { return (e.word >= m_.nWords() ? -8.f : e.word >= 0 ? m_.uni(e.word) : -30.f) - e.cost; };
    if (E.size() > 160) { std::nth_element(E.begin(), E.begin() + 160, E.end(), [&](const Edge& a, const Edge& b) { return key(a) > key(b); }); if (pins_.empty()) E.resize(160); }
    for (size_t q = 0; q < from.size(); q++) {
      LmState st{from[q].word >= 0 ? from[q].word : (from[q].word <= -1000 ? -(from[q].word + 1000) : int(W_UNK)), from[q].bi};
      for (const Edge& e : E) {
        float bonus = 0;
        if (!pins_.empty()) {
          char16_t raw[2] = {0, 0}; int tn = 1; const char16_t* t = raw;
          std::u16string tmp;
          if (e.word >= m_.nWords()) { tmp = u_->extraText(e.word - m_.nWords()); t = tmp.data(); tn = int(tmp.size()); }
          else if (e.word >= 0) t = m_.wordPtr(e.word, &tn);
          else if (e.word == -3) raw[0] = pins_[size_t(pinAt_[size_t(i)])].c;
          if (tn != e.nu) continue;
          if (!pinOk(i, e.ends, e.nu, t, &bonus)) continue;
        }
        if (e.word < 0) { push(int(q), j, e.word == -3 ? -3 : -2, from[q].s - e.cost + bonus, -1, e.nu, e.ends); continue; }
        LmState ns; float s = lmScore(st, e.word, &ns);
        push(int(q), j, e.word, from[q].s + s - e.cost + bonus, ns.bi, e.nu, e.ends);
      }
    }
    E.clear();
  }
  // 控制中間結果大小
  for (int j : used) {
    auto& b = beam_[size_t(j)];
    if (b.size() > 6000) { std::nth_element(b.begin(), b.begin() + 600, b.end(), [](const Hyp& x, const Hyp& y) { return x.s > y.s; }); b.resize(600); }
  }
}

void Decoder::decode(const std::vector<Key>& keys, const std::vector<Pin>& pins, const LmState& ctx, const DecodeOptions& opt) {
  const int n = int(keys.size());
  int same = 0;
  bool reuse = !beam_.empty() && ctx.w1 == ctx_.w1 && ctx.bi == ctx_.bi && opt == opt_ && (!u_ || u_->version() == uver_);
  if (reuse && (pins.size() != pins_.size() || !std::equal(pins.begin(), pins.end(), pins_.begin(), [](const Pin& a, const Pin& b) { return a.s == b.s && a.e == b.e && a.c == b.c && a.hard == b.hard && a.w == b.w; }))) reuse = false;
  if (reuse) {
    while (same < n && same < int(keys_.size()) && keys[size_t(same)] == keys_[size_t(same)]) same++;
    const int ta = std::min(opt_.typoEnd, int(keys_.size())), tb = std::min(opt.typoEnd, n);
    if (same == n && same == int(keys_.size()) && (!opt.typo || ta == tb)) return;
    if (opt.typo && ta != tb) same = std::min(same, std::min(ta, tb) + 1);
  }
  if (sh_->tpats.size() > 1500) sh_->tpats.clear();
  opt_ = opt; ctx_ = ctx; pins_ = pins; keys_ = keys; uver_ = u_ ? u_->version() : 0;
  pinAt_.assign(size_t(n) + 1, -1); pinIn_.assign(size_t(n) + 1, 0);
  for (size_t p = 0; p < pins_.size(); p++) {
    if (pins_[p].s < 0 || pins_[p].e > n || pins_[p].s >= pins_[p].e) continue;
    if (pinAt_[size_t(pins_[p].s)] >= 0 && pins_[size_t(pinAt_[size_t(pins_[p].s)])].hard) continue;
    pinAt_[size_t(pins_[p].s)] = int(p);
    for (int x = pins_[p].s + 1; x < pins_[p].e; x++) pinIn_[size_t(x)] = 1;
  }
  beam_.resize(size_t(n) + 1); done_.resize(size_t(n) + 1);
  // 節點 j 的結果取決於 keys[0..j]，所以 j < same 的可沿用
  int first = reuse ? same : 0;
  if (first == 0) {
    beam_[0].clear(); Hyp h{}; h.s = 0; h.prev = -1; h.word = ctx.w1 >= 0 ? ctx.w1 : int(W_BOS); h.bi = ctx.bi; h.from = -1; beam_[0].push_back(h); done_[0] = 1; first = 1;
  }
  for (int j = first; j <= n; j++) { beam_[size_t(j)].clear(); done_[size_t(j)] = 0; }
  for (int i = std::max(0, first - (opt_.typo ? 26 : 44)); i < n; i++) expand(i, first);
  finalize(n);
}

void Decoder::release() { std::vector<std::vector<Hyp>>().swap(beam_); done_.clear(); keys_.clear(); pins_.clear(); for (auto& e : sh_->eg) if (e.capacity() > 2000) std::vector<Edge>().swap(e); }

std::vector<Word> Decoder::trace(int node, int idx) const {
  std::vector<Word> out;
  while (node > 0 && idx >= 0) {
    const Hyp& h = beam_[size_t(node)][size_t(idx)];
    Word w; w.s = h.from; w.e = node;
    for (int q = 0; q < h.nu; q++) w.ends.push_back(h.from + h.ends[q]);
    if (h.word <= -1000) { w.id = -1; const Key& k = keys_[size_t(h.from)]; w.text = k.t == K_LIT ? std::u16string(1, k.ch) : std::u16string(1, symChar(k)); if (k.t == K_END) w.text = u" "; }
    else if (h.word == -2) { w.id = -2; for (int x = h.from; x < node; x++) if (keys_[size_t(x)].t != K_END) w.text += symChar(keys_[size_t(x)]); w.ends.assign(1, node); }
    else if (h.word == -3) { w.id = -1; for (auto& p : pins_) if (p.s == h.from) w.text = std::u16string(1, p.c); }
    else { w.id = h.word; w.text = wordText(h.word); }
    out.push_back(w);
    idx = h.prev; node = h.from;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

std::u16string Decoder::wordText(int id) const {
  if (id < 0) return u"";
  return id < m_.nWords() ? m_.word(id) : u_->extraText(id - m_.nWords());
}

std::vector<Word> Decoder::best() const {
  if (keys_.empty() || beam_.empty() || beam_[keys_.size()].empty()) return {};
  return trace(int(keys_.size()), 0);
}
float Decoder::bestScore() const { return keys_.empty() || beam_[keys_.size()].empty() ? 0.f : beam_[keys_.size()][0].s; }

LmState Decoder::endState() const {
  if (keys_.empty() || beam_[keys_.size()].empty()) return ctx_;
  const Hyp& h = beam_[keys_.size()][0];
  LmState s; s.w1 = h.word >= 0 ? h.word : h.word <= -1000 ? -(h.word + 1000) : int(W_UNK); s.bi = h.bi;
  return s;
}

std::vector<std::vector<Word>> Decoder::nbest(int k) const {
  std::vector<std::vector<Word>> out; std::vector<std::u16string> seen;
  if (keys_.empty()) return out;
  const auto& b = beam_[keys_.size()];
  for (size_t i = 0; i < b.size() && int(out.size()) < k; i++) {
    auto p = trace(int(keys_.size()), int(i));
    std::u16string t; for (auto& w : p) t += w.text;
    if (std::find(seen.begin(), seen.end(), t) != seen.end()) continue;
    seen.push_back(t); out.push_back(p);
  }
  return out;
}

std::vector<Candidate> Decoder::candidates(int s, int mustEnd, const LmState& left, const std::vector<Word>& right) const {
  std::vector<Candidate> out;
  const int n = int(keys_.size());
  if (s < 0 || s >= n || !keys_[size_t(s)].sym()) return out;
  std::unordered_map<std::u16string, size_t> idx;
  auto rightScore = [&](const LmState& st, int e) {
    LmState a = st; float r = 0; int cnt = 0;
    for (const Word& w : right) {
      if (w.s < e) continue;
      if (w.s > e && cnt == 0) return -9.f;        // 沒有對齊的右文
      int id = w.id >= 0 ? w.id : w.id == -1 && !w.text.empty() ? litWord(w.text[0]) : int(W_UNK);
      LmState b; float x = lmScore(a, id, &b);
      if (w.id >= 0) r += x;
      a = b; if (++cnt >= 2) break;
    }
    return r;
  };
  auto add = [&](int e, int word, float cost, int nu, const uint8_t* ends, const uint16_t* syl) {
    if (mustEnd >= 0 && e != mustEnd) return;
    std::u16string t = wordText(word);
    if (int(t.size()) != nu) return;
    LmState ns; float sc = lmScore(left, word, &ns) - cost;
    sc += rightScore(ns, e);
    auto it = idx.find(t);
    if (it != idx.end() && out[it->second].e == e) { if (out[it->second].score >= sc) return; }
    Candidate c; c.text = t; c.s = s; c.e = e; c.score = sc; c.cost = cost; c.id = word;
    for (int q = 0; q < nu; q++) { c.ends.push_back(s + ends[q]); c.syl.push_back(syl[q]); }
    if (it != idx.end() && out[it->second].e == e) out[it->second] = c;
    else { idx[t] = out.size(); out.push_back(c); }
  };
  // 需要音節路徑：由節點往上找父節點代價高，改以字的讀音比對
  walk(keys_, s, [&](int j, bool usr, int node, float cost, int nu, const uint8_t* ends, int fz) {
    if (mustEnd >= 0 && j != mustEnd) return;
    if (nu == 1 && fz) return;
    auto emitWord = [&](int w, float c) {
      std::u16string t = wordText(w); if (int(t.size()) != nu) return;
      uint16_t syl[12]; int a = s;
      for (int q = 0; q < nu; q++) { int y = matchSyl(keys_, a, s + ends[q], t[size_t(q)]); syl[q] = uint16_t(y < 0 ? 0 : y); a = s + ends[q]; }
      add(j, w, c, nu, ends, syl);
    };
    if (usr) { for (int k : u_->trie()[size_t(node)].words) if (u_->extraAlive(k)) emitWord(m_.nWords() + k, cost); }
    else for (uint32_t e = m_.entryBegin(node); e < m_.entryEnd(node); e++) emitWord(m_.entryWord(e), cost + m_.entryCost(e));
  });
  std::sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
  return out;
}

float Decoder::matchCost(const std::vector<Key>& keys, int s, int e, char16_t c, bool allowFuzzy) const {
  if (s < 0 || e > int(keys.size()) || s >= e) return 99.f;
  if (keys[size_t(s)].t == K_LIT) return e == s + 1 && keys[size_t(s)].ch == c ? 0.f : 99.f;
  auto* rd = m_.readings(c);
  if (!rd) return 99.f;
  int v[4] = {0, 0, 0, 0}, tone = 0;
  for (int x = s; x < e; x++) {
    const Key& k = keys[size_t(x)];
    if (k.sym()) v[k.t] = k.v; else if (k.t == K_END) tone = 1; else if (k.t == K_TONE) tone = k.v; else return 99.f;
  }
  const Pat& p = pattern(v[1], v[2], v[3], tone, spaceBucket());
  float b = 99.f;
  for (auto& r : *rd) { if (p.cost[r.syl] >= INF || (p.fuzzy[r.syl] && !allowFuzzy)) continue; b = std::min(b, p.cost[r.syl] + 0.2f * r.cost); }
  return b;
}

int Decoder::matchSyl(const std::vector<Key>& keys, int s, int e, char16_t c) const {
  auto* rd = m_.readings(c);
  if (!rd) return -1;
  int v[4] = {0, 0, 0, 0}, tone = 0;
  for (int x = s; x < e; x++) { const Key& k = keys[size_t(x)]; if (k.sym()) v[k.t] = k.v; else if (k.t == K_END) tone = 1; else if (k.t == K_TONE) tone = k.v; }
  const Pat& p = pattern(v[1], v[2], v[3], tone, spaceBucket());
  int b = -1; float bc = INF;
  for (auto& r : *rd) { float x = p.cost[r.syl] + r.cost; if (x < bc) { bc = x; b = r.syl; } }
  return b >= 0 ? b : (*rd)[0].syl;
}

std::vector<int> Decoder::segment(const std::u16string& t) const {
  // 一元 Viterbi 斷詞
  const int n = int(t.size());
  std::vector<float> b(size_t(n) + 1, -INF); std::vector<int> bl(size_t(n) + 1, 0), bw(size_t(n) + 1, W_UNK); b[0] = 0;
  for (int i = 0; i < n; i++)
    for (int L = 1; L <= 7 && i + L <= n; L++) {
      int w = m_.findWord(t.substr(size_t(i), size_t(L)));
      float s = w >= 0 ? m_.uni(w) : -30.f;
      if (w < 0 && L > 1) continue;
      if (b[size_t(i)] + s > b[size_t(i + L)]) { b[size_t(i + L)] = b[size_t(i)] + s; bl[size_t(i + L)] = L; bw[size_t(i + L)] = w < 0 ? int(W_UNK) : w; }
    }
  std::vector<int> o;
  for (int i = n; i > 0; i -= bl[size_t(i)]) o.push_back(bw[size_t(i)]);
  std::reverse(o.begin(), o.end());
  return o;
}

LmState Decoder::advance(const LmState& st, const std::u16string& text) const {
  LmState s = st;
  size_t i = 0;
  while (i < text.size()) {
    if (isHan(text[i])) {
      size_t j = i; while (j < text.size() && isHan(text[j])) j++;
      for (int w : segment(text.substr(i, j - i))) { LmState ns; m_.score(s, w, &ns); s = ns; }
      i = j;
    } else {
      if (text[i] == '\n' || text[i] == '\r') { s = LmState(); i++; continue; }
      int w = litWord(text[i]); i++;
      if ((w == W_ENG || w == W_NUM) && s.w1 == w) continue;
      LmState ns; m_.score(s, w, &ns); s = ns;
    }
  }
  return s;
}

LmState Decoder::contextState(const std::u16string& before) const {
  size_t n = before.size(), a = n > 24 ? n - 24 : 0;
  return advance(LmState(), before.substr(a));
}

std::u16string Decoder::predict(const std::vector<Word>& path, const LmState& ctx, float minP, int maxChars, float* conf) const {
  if (conf) *conf = 0;
  // 沿最佳路徑推進，並記下最後三個詞各自之前的狀態與累計機率
  LmState st = ctx; struct Tail { LmState before; std::u16string txt; float lp; }; std::vector<Tail> tail;
  for (const Word& w : path) {
    LmState ns; int id = w.id >= 0 ? w.id : w.id == -1 && !w.text.empty() ? litWord(w.text[0]) : int(W_UNK); float lp = -20.f;
    if (id < m_.nWords()) lp = m_.score(st, id, &ns); else { ns.w1 = W_UNK; ns.bi = -1; }
    if (w.id >= 0) { for (Tail& t : tail) { t.txt += w.text; t.lp += lp; } tail.push_back({st, w.text, lp}); if (tail.size() > 3) tail.erase(tail.begin()); } else tail.clear();
    st = ns;
  }
  std::u16string out; float cum = 1.f;
  // 1) 最後一到三個詞可能是更長的詞的前半：比較「整個長詞」與「目前拆法」的機率
  float bestQ = 0; int bestW = -1; LmState bestB; size_t bestN = 0;
  for (const Tail& t : tail) {
    if (t.txt.size() > 6) continue;
    const float pc = std::exp(t.lp); float sum = 0, bp = 0; int bw = -1; std::unordered_map<int, float> seen;
    m_.successors(t.before, [&](int w, float lp, bool) {
      if (lp < -13.f) return;
      int n; const char16_t* q = m_.wordPtr(w, &n);
      if (n <= int(t.txt.size()) || memcmp(q, t.txt.data(), t.txt.size() * 2) != 0) return;
      if (!seen.emplace(w, lp).second) return;
      float p = std::exp(lp); sum += p; if (p > bp) { bp = p; bw = w; }
    });
    float q = bw >= 0 ? bp / (pc + sum + 1e-12f) : 0.f;
    if (q > bestQ) { bestQ = q; bestW = bw; bestB = t.before; bestN = t.txt.size(); }
  }
  if (bestQ >= minP + 0.08f) {
    std::u16string w = m_.word(bestW);
    if (!blocked(w)) { out = w.substr(bestN); cum = bestQ; LmState ns; m_.score(bestB, bestW, &ns); st = ns; }
  }
  // 2) 逐詞往後延伸（conf 為負表示屬於「下一詞」型）
  const bool completion = !out.empty();
  float th = 0.70f;             // 實測離線猜下一詞命中率偏低，只在很有把握時才顯示
  while (int(out.size()) < maxChars) {
    float bp = 0; int bw = -1;
    m_.successors(st, [&](int w, float lp, bool) { float p = std::exp(lp); if (p > bp && w > W_NUM) { bp = p; bw = w; } });
    if (bw < 0 || bp < th || cum * bp < 0.22f) break;
    std::u16string w = m_.word(bw);
    if (!isHan(w[0]) || blocked(w)) break;
    out += w; cum *= bp; LmState ns; m_.score(st, bw, &ns); st = ns;
  }
  if (conf) *conf = out.empty() ? 0.f : completion ? cum : -cum;
  return out;
}
}  // namespace ss
