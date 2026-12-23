#pragma once
// 按空白自動補標點：判斷一小句後面該不該是問號（線性模型，權重由真實語料訓練，見 tools/marktrain.cpp）
#include <cstdint>
#include <string>
#include "zhuyin.h"
namespace ss {
// 目前這一小句（後面還沒打）是不是問句；next＝已知的下一小句（重新判斷前一個標點時用）。回傳對數勝算，越大越像問句
float askScore(const std::u16string& clause);
float askScore(const std::u16string& clause, const std::u16string& next);
bool startsNew(const std::u16string& clause);   // 這一小句是不是另起一句（有自己的主詞、連接詞，或客套話）
bool isAsk(const std::u16string& clause);       // 先當作句尾判斷
bool isAsk(const std::u16string& clause, const std::u16string& next);

namespace markf {
constexpr int BITS = 15; constexpr uint32_t MASK = (1u << BITS) - 1;
inline char16_t norm(char16_t c) { return isHan(c) ? c : (c >= '0' && c <= '9') ? u'0' : ((c | 32) >= 'a' && (c | 32) <= 'z') ? u'a' : u'-'; }
inline uint32_t h(uint32_t kind, uint32_t a, uint32_t b = 0, uint32_t c = 0) { uint32_t x = kind * 0x9E3779B1u; for (uint32_t v : {a, b, c}) { x ^= v; x *= 0x85EBCA6Bu; x ^= x >> 15; } x *= 0xC2B2AE35u; return (x ^ (x >> 16)) & MASK; }
inline uint32_t lenBucket(size_t n) { return n <= 4 ? uint32_t(n) : n <= 6 ? 5 : n <= 9 ? 6 : n <= 14 ? 7 : 8; }
// 對每個特徵呼叫 f(索引)
template <class F> void ends(const std::u16string& s, uint32_t k, F f) {      // 開頭與結尾的 1～3 個字
  const size_t n = s.size(); f(h(k, lenBucket(n))); if (!n) return;
  f(h(k + 1, s[0])); f(h(k + 2, s[n - 1])); if (n >= 2) { f(h(k + 3, s[0], s[1])); f(h(k + 4, s[n - 2], s[n - 1])); } if (n >= 3) { f(h(k + 5, s[0], s[1], s[2])); f(h(k + 6, s[n - 3], s[n - 2], s[n - 1])); }
}
// 語法線索：0 沒有疑問詞、1 疑問詞在句尾、2 疑問詞在句中、3 有疑問詞但前面是「不知道、看看、無論…」這類（通常不是在發問）、4 以「要不要、可不可以…」開頭、5 「你／他／這…要不要…」
int cue(const std::u16string& s);
template <class F> void feats(const std::u16string& s, F f) {
  const size_t n = s.size(); f(h(1, 0)); ends(s, 10, f); const uint32_t q = uint32_t(cue(s)); f(h(5, q)); f(h(6, q, lenBucket(n))); if (n >= 2) { f(h(7, q, s[0], s[1])); f(h(8, q, s[n - 2], s[n - 1])); } if (n) f(h(9, q, s[0]));
  for (size_t i = 0; i < n; i++) { f(h(2, s[i])); if (i + 1 < n) f(h(3, s[i], s[i + 1])); if (i + 2 < n) f(h(4, s[i], s[i + 1], s[i + 2])); }
}
template <class F> void feats2(const std::u16string& s, const std::u16string& nx, F f) {
  const size_t n = s.size(), m = nx.size(); f(h(31, 0)); ends(s, 40, f); ends(nx, 50, f);
  const uint32_t q = uint32_t(cue(s)), r = uint32_t(cue(nx)); f(h(61, q)); f(h(62, q, r)); f(h(63, q, lenBucket(n), lenBucket(m))); if (n >= 2) { f(h(64, q, s[0], s[1])); f(h(65, q, s[n - 2], s[n - 1])); } if (m) { f(h(66, q, nx[0])); f(h(67, q, r, nx[m - 1])); } if (m >= 2) f(h(68, q, nx[0], nx[1]));
  for (size_t i = 0; i < n; i++) { f(h(32, s[i])); if (i + 1 < n) f(h(33, s[i], s[i + 1])); if (i + 2 < n) f(h(34, s[i], s[i + 1], s[i + 2])); }
  for (size_t i = 0; i < m; i++) { f(h(35, nx[i])); if (i + 1 < m) f(h(36, nx[i], nx[i + 1])); }
  if (n && m) f(h(37, s[n - 1], nx[0]));
}
inline std::u16string clean(const std::u16string& s) { std::u16string o; for (char16_t c : s) { char16_t x = norm(c); if (isHan(x) || o.empty() || o.back() != x) o += x; } return o.size() > 40 ? o.substr(o.size() - 40) : o; }
}  // namespace markf
}  // namespace ss
