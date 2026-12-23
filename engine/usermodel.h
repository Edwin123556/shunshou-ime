#pragma once
// 使用者學習：自造詞、選字偏好（一元/二元）、常打句子
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "model.h"

namespace ss {

inline uint64_t hashText(const char16_t* p, size_t n) {
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; h ^= h >> 31; }
  return h ? h : 1;
}
inline uint64_t hashText(const std::u16string& s) { return hashText(s.data(), s.size()); }
inline uint64_t hashPair(uint64_t a, uint64_t b) { uint64_t h = a * 0x9E3779B97F4A7C15ull ^ (b + 0x7F4A7C15ull + (a << 6) + (a >> 2)); h ^= h >> 29; return h ? h : 1; }

class UserModel {
 public:
  explicit UserModel(const Model& m);

  // ---- 解碼時使用 ----
  struct UNode { std::map<uint16_t, int> ch; std::vector<int> words; };
  const std::vector<UNode>& trie() const { return trie_; }
  int nExtra() const { return int(extra_.size()); }
  const std::u16string& extraText(int k) const { return extra_[size_t(k)].text; }
  bool extraAlive(int k) const { return extra_[size_t(k)].count > 0; }
  float extraUni(int k) const;                         // 自造詞的一元 logP
  uint64_t wordHash(int w) const;                      // 基本詞或自造詞
  bool touched(int w) const { return w < int(touched_.size()) ? touched_[size_t(w)] != 0 : true; }
  float boosted(uint64_t prev, uint64_t word, float lm) const;   // 套用個人偏好後的 logP
  uint32_t version() const { return version_; }

  // ---- 學習 ----
  struct Item { std::u16string text; std::vector<uint16_t> syl; bool user; bool han; float w; };
  // 一段送出的結果。user=true 表示使用者親自選過
  // 只有使用者親自改過（或 AI 確認過）的詞才會建立新的偏好；沒改就送出的不算，以免把沒發現的錯字學進去
  void learn(const std::vector<Item>& seg, const std::u16string& prevText);
  void unlearn(const std::u16string& prevText, const std::u16string& word);      // 使用者把 word 改掉了
  void addPhrase(const std::u16string& text, const std::vector<uint16_t>& syl, float weight);
  bool removePhrase(const std::u16string& text);
  void addSentence(const std::u16string& s);
  // 以開頭比對常打句子，回傳後續文字與信心
  std::u16string completeSentence(const std::u16string& prefix, float* conf) const;
  void clear();

  std::string serialize() const;
  bool deserialize(const std::string& data);
  bool dirty() const { return dirty_; }
  void clean() { dirty_ = false; }
  size_t statCount() const { return uni_.size() + bi_.size() + sent_.size() + extra_.size(); }
  void setToday(int d) { today_ = d; }

 private:
  struct Stat { std::u16string a, b; float c = 0; int day = 0; };
  struct Extra { std::u16string text; std::vector<uint16_t> syl; float count; int day; };
  float dec(float c, int day) const;
  void bump(std::unordered_map<uint64_t, Stat>& m, uint64_t k, const std::u16string& a, const std::u16string& b, float w);
  void touch(uint64_t h, const std::u16string& s);
  void insertTrie(int k);
  void prune();
  const Model& m_;
  std::vector<uint64_t> baseHash_;
  std::vector<uint8_t> touched_;
  std::unordered_map<uint64_t, Stat> uni_, bi_, ctx_, sent_, prov_;
  std::vector<Extra> extra_;
  std::unordered_map<uint64_t, std::vector<int>> extraIdx_;
  std::vector<UNode> trie_;
  double total_ = 0;
  int today_ = 0;
  bool dirty_ = false;
  uint32_t version_ = 1;
};
}  // namespace ss
