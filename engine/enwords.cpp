#include "enwords.h"
#include <algorithm>
#include <cstring>

namespace ss {
bool EnWords::open(const void* data, size_t size) {
  n_ = 0; const uint8_t* p = (const uint8_t*)data; if (!p || size < 12 || memcmp(p, "ENW1", 4)) return false;
  auto u32 = [](const uint8_t* q) { return uint32_t(q[0]) | uint32_t(q[1]) << 8 | uint32_t(q[2]) << 16 | uint32_t(q[3]) << 24; };
  const uint32_t n = u32(p + 4), b = u32(p + 8); if (!n || b != (n + 15) / 16 || size < 12 + 4 * size_t(b)) return false;
  off_ = p + 12; body_ = off_ + 4 * size_t(b); len_ = size - 12 - 4 * size_t(b); blocks_ = b;
  for (uint32_t i = 0; i < b; i++) if (at(i) >= len_ || size_t(at(i)) + 1 + body_[at(i)] > len_) return false;
  n_ = n; return true;
}

bool EnWords::has(const std::string& w) const {
  if (!n_ || w.empty()) return false;
  auto head = [&](uint32_t b) { const uint8_t* p = body_ + at(b); return std::string((const char*)p + 1, p[0]); };
  uint32_t lo = 0, hi = blocks_; while (lo < hi) { const uint32_t m = (lo + hi) / 2; if (head(m) <= w) lo = m + 1; else hi = m; }
  if (!lo) return false;
  size_t q = at(lo - 1); const size_t end = lo < blocks_ ? at(lo) : len_; std::string cur((const char*)body_ + q + 1, body_[q]); q += 1 + size_t(body_[q]);
  while (true) {
    if (cur == w) return true;
    if (cur > w || q + 2 > end) return false;
    const size_t same = body_[q], more = body_[q + 1]; q += 2; if (same > cur.size() || q + more > end) return false;
    cur.resize(same); cur.append((const char*)body_ + q, more); q += more;
  }
}

std::vector<std::string> EnWords::odd(const std::u16string& text) const {
  std::vector<std::string> out; if (!n_) return out;
  auto letter = [](char16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }; auto lower = [](char16_t c) { return c >= 'a' && c <= 'z'; };
  bool start = true;                                         // 句首：大寫開頭不一定是人名
  for (size_t i = 0; i < text.size();) {
    if (text[i] <= ' ' || text[i] >= 0x2E80 || text[i] == 0xA0) { if (text[i] == '\n' || text[i] >= 0x2E80) start = true; i++; continue; }
    size_t j = i; std::u16string c; while (j < text.size() && text[j] > ' ' && text[j] < 0x2E80 && text[j] != 0xA0) { c += text[j] == 0x2019 || text[j] == 0x2018 ? u'\'' : text[j]; j++; }
    i = j; bool skip = std::count(c.begin(), c.end(), u'/') > 1 || c[0] == '/';
    for (size_t k = 0; k < c.size(); k++) if ((c[k] >= '0' && c[k] <= '9') || (c[k] < 0x80 && strchr("@_\\#=<>{}[]`$%^|~*+", c[k])) || (c[k] == '.' && k && k + 1 < c.size() && letter(c[k - 1]) && letter(c[k + 1])) || (c[k] == ':' && k + 1 < c.size() && c[k + 1] == '/')) skip = true;      // 網址、檔名、型號、程式碼
    if (!skip) for (size_t k = 0; k < c.size();) {
      if (!letter(c[k])) { if (c[k] == '.' || c[k] == '?' || c[k] == '!') start = true; k++; continue; }
      size_t e = k; std::string raw, low; bool caps = false; while (e < c.size() && (letter(c[e]) || (c[e] == '\'' && e + 1 < c.size() && letter(c[e + 1])))) { raw += char(c[e]); low += char(lower(c[e]) || c[e] == '\'' ? c[e] : c[e] + 32); if (e > k && letter(c[e]) && !lower(c[e])) caps = true; e++; }
      const bool foreign = (e < c.size() && c[e] >= 0xC0) || (k && c[k - 1] >= 0xC0), first = start; k = e; start = false;
      if (caps || foreign || (!lower(char16_t(raw[0])) && !first)) continue;                  // 縮寫、駝峰、人名
      bool ok; const size_t ap = low.find('\'');
      if (raw[0] == 'i' && (raw.size() == 1 || ap == 1)) ok = false;                          // i、i'm 應該大寫
      else if (raw.size() == 1) ok = true;
      else ok = has(low) || (raw[0] < 'a' && has('=' + low)) || (ap != std::string::npos && ((low.compare(ap, std::string::npos, "'s") == 0 || low.compare(ap, std::string::npos, "'d") == 0 || low.compare(ap, std::string::npos, "'ll") == 0) && (has(low.substr(0, ap)) || (raw[0] < 'a' && has('=' + low.substr(0, ap))))));
      if (!ok && std::find(out.begin(), out.end(), raw) == out.end() && out.size() < 12) out.push_back(raw);
    }
    if (!c.empty() && (c.back() == '.' || c.back() == '?' || c.back() == '!')) start = true;
  }
  return out;
}
}  // namespace ss
