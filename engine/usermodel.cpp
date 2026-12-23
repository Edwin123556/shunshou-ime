#include "usermodel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace ss {
static const float RHO = 0.35f;       // 個人資料的權重上限
static const float HALF_LIFE = 60.f;  // 天

UserModel::UserModel(const Model& m) : m_(m) {
  baseHash_.resize(size_t(m.nWords()));
  for (int w = 0; w < m.nWords(); w++) { int n; const char16_t* p = m.wordPtr(w, &n); baseHash_[size_t(w)] = hashText(p, size_t(n)); }
  touched_.assign(size_t(m.nWords()), 0);
  trie_.resize(1);
  today_ = int(time(nullptr) / 86400);
}

float UserModel::dec(float c, int day) const {
  int d = today_ - day;
  return d <= 0 ? c : c * std::pow(0.5f, float(d) / HALF_LIFE);
}

uint64_t UserModel::wordHash(int w) const {
  if (w < 0) return 2;
  if (w < int(baseHash_.size())) return baseHash_[size_t(w)];
  size_t k = size_t(w) - baseHash_.size();
  return k < extra_.size() ? hashText(extra_[k].text) : 2;
}

float UserModel::extraUni(int k) const {
  const Extra& e = extra_[size_t(k)];
  float c = dec(e.count, e.day);
  return -11.0f + 1.2f * std::log(1.f + c);
}

float UserModel::boosted(uint64_t prev, uint64_t word, float lm) const {
  auto u = uni_.find(word);
  if (u == uni_.end()) return lm;
  float cu = dec(u->second.c, u->second.day);
  float pu = cu / float(total_ + 400.0);
  float pb = 0;
  auto b = bi_.find(hashPair(prev, word));
  if (b != bi_.end()) {
    float cb = dec(b->second.c, b->second.day);
    auto c = ctx_.find(prev);
    float cc = c == ctx_.end() ? cb : std::max(cb, dec(c->second.c, c->second.day));
    pb = cb / (cc + 1.5f);
  }
  float p = RHO * (0.7f * pb + 0.3f * pu);
  return p <= 0 ? lm : std::log(std::exp(lm) + p);
}

void UserModel::touch(uint64_t h, const std::u16string& s) {
  (void)h;
  int w = m_.findWord(s);
  if (w >= 0) touched_[size_t(w)] = 1;
}

void UserModel::bump(std::unordered_map<uint64_t, Stat>& m, uint64_t k, const std::u16string& a, const std::u16string& b, float w) {
  Stat& s = m[k];
  if (s.c == 0) { s.a = a; s.b = b; }
  s.c = std::min(200.f, dec(s.c, s.day) + w);
  s.day = today_;
}

void UserModel::insertTrie(int k) {
  int n = 0;
  for (uint16_t s : extra_[size_t(k)].syl) {
    auto it = trie_[size_t(n)].ch.find(s);
    if (it == trie_[size_t(n)].ch.end()) { int nn = int(trie_.size()); trie_[size_t(n)].ch[s] = nn; trie_.emplace_back(); n = nn; }
    else n = it->second;
  }
  auto& w = trie_[size_t(n)].words;
  if (std::find(w.begin(), w.end(), k) == w.end()) w.push_back(k);
}

void UserModel::addPhrase(const std::u16string& text, const std::vector<uint16_t>& syl, float weight) {
  if (text.size() < 2 || text.size() > 8 || syl.size() != text.size()) return;
  uint64_t h = hashText(text);
  if (m_.findWord(text) >= 0) {   // 已在主詞庫：只加偏好
    bump(uni_, h, text, u"", weight); total_ += weight; touch(h, text); dirty_ = true; version_++; return;
  }
  for (int k : extraIdx_[h])
    if (extra_[size_t(k)].syl == syl) {
      Extra& e = extra_[size_t(k)];
      e.count = std::min(200.f, std::max(0.f, dec(e.count, e.day)) + weight); e.day = today_; dirty_ = true; version_++; return;
    }
  int k = int(extra_.size());
  extra_.push_back({text, syl, weight, today_});
  extraIdx_[h].push_back(k);
  insertTrie(k);
  dirty_ = true; version_++;
}

bool UserModel::removePhrase(const std::u16string& text) {
  uint64_t h = hashText(text);
  bool any = false;
  auto it = extraIdx_.find(h);
  if (it != extraIdx_.end()) for (int k : it->second) if (extra_[size_t(k)].count > 0) { extra_[size_t(k)].count = 0; any = true; }
  if (uni_.erase(h)) any = true;
  if (any) { dirty_ = true; version_++; }
  return any;
}

void UserModel::learn(const std::vector<Item>& seg, const std::u16string& prevText) {
  // 1) 詞與前後文偏好
  std::u16string ptxt = prevText.empty() ? std::u16string(u"<s>") : prevText;
  uint64_t p = hashText(ptxt); bool prevSure = false, prevOne = false;
  for (const Item& it : seg) {
    if (it.text.empty()) continue;
    uint64_t h = hashText(it.text); const bool sure = it.user || it.w >= 1.5f;
    if (it.han) {
      const uint64_t hp = hashPair(p, h);
      if (sure || prevSure) {                      // 改過的詞，以及它後面那個詞的搭配
        // 單字（在/再、他/她…）主要看後面接什麼；前文的份量放輕，免得換個句子又改錯
        float w = sure ? (it.text.size() == 1 ? it.w * 0.35f : it.w) : prevOne ? 3.f : 1.5f;
        if (sure) { bump(uni_, h, it.text, u"", w); total_ += w; }
        else if (!uni_.count(h)) { bump(uni_, h, it.text, u"", 0.2f); total_ += 0.2; }
        touch(h, it.text); bump(bi_, hp, ptxt, it.text, w); bump(ctx_, p, ptxt, u"", w);
      } else {                                     // 沒改過：只讓原本就有的偏好維持新鮮
        auto u = uni_.find(h); if (u != uni_.end()) { bump(uni_, h, it.text, u"", 0.2f); total_ += 0.2; }
        if (bi_.count(hp)) { bump(bi_, hp, ptxt, it.text, 0.3f); bump(ctx_, p, ptxt, u"", 0.3f); }
        else if (ctx_.count(p)) bump(ctx_, p, ptxt, u"", 0.3f);      // 同樣前文接了別的詞：降低原本偏好的比例
      }
    }
    prevSure = it.han && sure; prevOne = it.text.size() == 1; p = h; ptxt = it.text;
  }
  // 2) 造詞：相鄰的零散單字（人名、專有名詞）。親自選過→立即收；否則出現三次才收
  size_t i = 0;
  while (i < seg.size()) {
    if (!(seg[i].han && seg[i].text.size() == 1)) { i++; continue; }
    size_t j = i; bool user = false;
    while (j < seg.size() && seg[j].han && seg[j].text.size() == 1) { user = user || seg[j].user; j++; }
    size_t n = j - i;
    if (n >= 2 && n <= 4) {
      std::u16string t; std::vector<uint16_t> s; bool ok = true;
      for (size_t k = i; k < j; k++) { t += seg[k].text; if (seg[k].syl.size() != 1) { ok = false; break; } s.push_back(seg[k].syl[0]); }
      if (ok && m_.findWord(t) < 0) {
        int common = 0;                         // 全是高頻虛字的組合不收（例：的是、我就）
        for (char16_t c : t) { int w = m_.charWord(c); if (w >= 0 && m_.uni(w) > -6.8f) common++; }
        if (common * 2 < int(n) || (user && common < int(n))) {
          uint64_t h = hashText(t);
          bump(prov_, h, t, u"", user ? 3.f : 1.f);
          if (prov_[h].c >= 2.9f) addPhrase(t, s, 1.5f);
        }
      }
    }
    i = j;
  }
  dirty_ = true; version_++;
  if (uni_.size() > 24000 || bi_.size() > 60000 || sent_.size() > 6000 || prov_.size() > 8000) prune();
}

void UserModel::unlearn(const std::u16string& prevText, const std::u16string& word) {
  std::u16string ptxt = prevText.empty() ? std::u16string(u"<s>") : prevText; uint64_t h = hashText(word), hp = hashPair(hashText(ptxt), h);
  bool any = bi_.erase(hp) > 0; auto u = uni_.find(h);
  if (u != uni_.end()) { float c = dec(u->second.c, u->second.day), d = std::min(c, 3.f); total_ = std::max(0.0, total_ - d); u->second.c = c - d; u->second.day = today_; if (u->second.c < 0.2f) uni_.erase(u); any = true; }
  if (any) { dirty_ = true; version_++; }
}

void UserModel::addSentence(const std::u16string& s) {
  if (s.size() < 4 || s.size() > 60) return;
  bump(sent_, hashText(s), s, u"", 1.f);
  dirty_ = true;
}

std::u16string UserModel::completeSentence(const std::u16string& prefix, float* conf) const {
  if (conf) *conf = 0;
  if (prefix.size() < 2) return u"";
  std::unordered_map<uint64_t, std::pair<std::u16string, float>> cand;
  float tot = 0;
  for (auto& kv : sent_) {
    const std::u16string& s = kv.second.a;
    if (s.size() <= prefix.size() || s.compare(0, prefix.size(), prefix) != 0) continue;
    float c = dec(kv.second.c, kv.second.day);
    std::u16string rest = s.substr(prefix.size());
    auto& e = cand[hashText(rest)]; e.first = rest; e.second += c; tot += c;
  }
  const std::pair<std::u16string, float>* best = nullptr;
  for (auto& kv : cand) if (!best || kv.second.second > best->second || (kv.second.second == best->second && kv.second.first < best->first)) best = &kv.second;
  if (!best || best->second < 1.8f) return u"";      // 至少打過兩次
  if (conf) *conf = best->second / (tot + 0.5f);
  return best->first;
}

void UserModel::prune() {
  auto cut = [&](std::unordered_map<uint64_t, Stat>& m, size_t keep) {
    if (m.size() <= keep) return;
    std::vector<std::pair<float, uint64_t>> v; v.reserve(m.size());
    for (auto& kv : m) v.push_back({dec(kv.second.c, kv.second.day), kv.first});
    std::nth_element(v.begin(), v.begin() + long(v.size() - keep), v.end());
    for (size_t i = 0; i < v.size() - keep; i++) m.erase(v[i].second);
  };
  cut(uni_, 18000); cut(bi_, 45000); cut(sent_, 4500); cut(prov_, 5000); cut(ctx_, 20000);
}

void UserModel::clear() {
  uni_.clear(); bi_.clear(); ctx_.clear(); sent_.clear(); prov_.clear(); extra_.clear(); extraIdx_.clear();
  trie_.clear(); trie_.resize(1); total_ = 0; std::fill(touched_.begin(), touched_.end(), 0); dirty_ = true; version_++;
}

std::string UserModel::serialize() const {
  std::string o = "#ShunShouUser 2\n";
  char buf[64];
  auto num = [&](float c, int d) { snprintf(buf, sizeof buf, "\t%.2f\t%d\n", double(c), d); o += buf; };
  for (auto& e : extra_) {
    if (e.count <= 0) continue;
    o += "W\t" + toUtf8(e.text) + "\t";
    for (size_t i = 0; i < e.syl.size(); i++) { snprintf(buf, sizeof buf, "%s%d", i ? " " : "", m_.sylCodeAt(e.syl[i])); o += buf; }
    num(e.count, e.day);
  }
  for (auto& kv : uni_) { o += "U\t" + toUtf8(kv.second.a); num(kv.second.c, kv.second.day); }
  for (auto& kv : bi_) { if (kv.second.a.empty()) continue; o += "B\t" + toUtf8(kv.second.a) + "\t" + toUtf8(kv.second.b); num(kv.second.c, kv.second.day); }
  for (auto& kv : sent_) { o += "S\t" + toUtf8(kv.second.a); num(kv.second.c, kv.second.day); }
  return o;
}

bool UserModel::deserialize(const std::string& d) {
  if (d.compare(0, 14, "#ShunShouUser ") != 0) return false;
  const bool v1 = d.compare(14, 1, "1") == 0;      // 0.1 版會把沒改過的錯字也學進去：只留下明確改過、或重複使用過的
  std::unordered_map<std::string, float> used;
  if (v1) { size_t q = 0; while (q != std::string::npos && q < d.size()) { size_t e = d.find('\n', q); std::string l = d.substr(q, e == std::string::npos ? e : e - q); q = e == std::string::npos ? e : e + 1; if (l.compare(0, 2, "U\t") == 0) { size_t t = l.find('\t', 2); if (t != std::string::npos) used[l.substr(2, t - 2)] = float(atof(l.c_str() + t + 1)); } } }
  clear();
  size_t p = d.find('\n');
  while (p != std::string::npos && p + 1 < d.size()) {
    size_t q = d.find('\n', p + 1);
    std::string l = d.substr(p + 1, (q == std::string::npos ? d.size() : q) - p - 1);
    p = q;
    std::vector<std::string> a; size_t i = 0;
    while (true) { size_t t = l.find('\t', i); a.push_back(l.substr(i, t == std::string::npos ? t : t - i)); if (t == std::string::npos) break; i = t + 1; }
    if (a.size() < 4 || a[0].size() != 1) continue;
    float c = float(atof(a[a.size() - 2].c_str())); int day = atoi(a.back().c_str());
    if (!(c > 0) || c > 1e6f) continue;
    if (v1 && (a[0] == "W" ? used[a[1]] < 1.4f : a[0] == "S" ? c < 1.9f : c < 2.9f)) continue;
    std::u16string t = toUtf16(a[1]);
    if (a[0] == "W" && a.size() == 5) {
      std::vector<uint16_t> s; const char* z = a[2].c_str(); char* e; bool ok = true;
      while (*z) { long v = strtol(z, &e, 10); if (e == z) break; int k = m_.sylIndex(int(v)); if (k < 0) { ok = false; break; } s.push_back(uint16_t(k)); z = e; }
      if (!ok || s.size() != t.size() || t.size() < 2) continue;
      int k = int(extra_.size()); extra_.push_back({t, s, c, day}); extraIdx_[hashText(t)].push_back(k); insertTrie(k);
    } else if (a[0] == "U") { Stat& s = uni_[hashText(t)]; s.a = t; s.c = c; s.day = day; total_ += c; touch(0, t); }
    else if (a[0] == "B" && a.size() == 5) {
      std::u16string b = toUtf16(a[2]); uint64_t pa = hashText(t);
      Stat& s = bi_[hashPair(pa, hashText(b))]; s.a = t; s.b = b; s.c = c; s.day = day;
      Stat& x = ctx_[pa]; x.a = t; x.c = dec(x.c, x.day) + dec(c, day); x.day = today_;
    } else if (a[0] == "S") { Stat& s = sent_[hashText(t)]; s.a = t; s.c = c; s.day = day; }
  }
  dirty_ = v1; version_++;
  return true;
}
}  // namespace ss
