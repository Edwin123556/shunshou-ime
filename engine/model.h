#pragma once
// 模型：詞庫字首樹 + 三元語言模型，唯讀記憶體映射
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "model_format.h"
#include "zhuyin.h"

namespace ss {

struct LmState { int w1 = W_BOS; int bi = -1; };   // 前一詞、(前二,前一) 的二元索引

class Model {
 public:
  ~Model();
  bool open(const char* utf8Path, std::string* err);
  bool attach(const void* p, size_t n, std::string* err);
  void warm() const;                           // 把整個詞庫先讀進記憶體，避免打字時才去硬碟找

  int nWords() const { return int(h_->nWords); }
  int nSyl() const { return int(h_->nSyl); }
  int sylCodeAt(int s) const { return syl_[s]; }
  int sylIndex(int code) const { return code >= 0 && code < 8192 ? sylIdx_[code] : -1; }

  // 語言模型（自然對數）
  float uni(int w) const { return up_[w]; }
  int findBi(int a, int b) const;
  float score(const LmState& s, int w, LmState* ns) const;
  // 列舉某狀態的後繼詞（三元 + 二元），回呼 f(word, logp)
  template <class F> void successors(const LmState& s, F f) const {
    if (s.bi >= 0)
      for (uint32_t i = tst_[s.bi]; i < tst_[s.bi + 1]; i++) f(int(tk_[i] >> 14), -float(tk_[i] & 16383) / LM_PSCALE, true);
    float bo = s.bi >= 0 ? biBow(s.bi) : 0.f;
    if (s.w1 >= 0 && s.w1 < nWords())
      for (uint32_t i = bst_[s.w1]; i < bst_[s.w1 + 1]; i++) f(int(bk_[i] >> 14), bo - float(bk_[i] & 16383) / LM_PSCALE, false);
  }

  // 同一句中相隔較遠的兩個詞的搭配程度（正＝常一起出現，負＝應該一起出現卻沒有）；沒有資料回傳 0
  bool hasPairs() const { return pk_ != nullptr; }
  bool pairWord(int w) const { return pk_ && w >= 0 && w < nWords() && pm_[w] > 0; }
  float pair(int w, int x) const;

  std::u16string word(int w) const { return std::u16string((const char16_t*)pool_ + wo_[w], wo_[w + 1] - wo_[w]); }
  const char16_t* wordPtr(int w, int* n) const { *n = int(wo_[w + 1] - wo_[w]); return (const char16_t*)pool_ + wo_[w]; }
  int wordLen(int w) const { return int(wo_[w + 1] - wo_[w]); }
  int findWord(const std::u16string& s) const;       // 詞 → 編號，無則 -1
  int charWord(char16_t c) const { auto it = charId_.find(c); return it == charId_.end() ? -1 : it->second; }

  // 字首樹
  uint32_t childBegin(int n) const { return nc_[n]; }
  uint32_t childEnd(int n) const { return nc_[n + 1]; }
  uint16_t nodeSyl(int n) const { return ns_[n]; }
  uint32_t entryBegin(int n) const { return ne_[n]; }
  uint32_t entryEnd(int n) const { return ne_[n + 1]; }
  int entryWord(uint32_t e) const { return int(en_[e] & 0xFFFFF); }
  float entryCost(uint32_t e) const { return float(en_[e] >> 20) / 256.f; }
  int rootChild(int syl) const { return rootChild_[syl]; }

  // 單字讀音：(音節索引, 代價)
  struct Reading { uint16_t syl; float cost; };
  const std::vector<Reading>* readings(char16_t c) const { auto it = read_.find(c); return it == read_.end() ? nullptr : &it->second; }

 private:
  float biBow(int i) const { return float(bb_[i]) / 4096.f - 12.f; }
  const ModelHeader* h_ = nullptr;
  const uint32_t *wo_ = nullptr, *bst_ = nullptr, *bk_ = nullptr, *tst_ = nullptr, *tk_ = nullptr, *nc_ = nullptr, *ne_ = nullptr, *en_ = nullptr;
  const uint16_t *pool_ = nullptr, *bb_ = nullptr, *syl_ = nullptr, *ns_ = nullptr;
  const float *up_ = nullptr, *ub_ = nullptr;
  const uint32_t *ps_ = nullptr, *pk_ = nullptr; const uint16_t* pm_ = nullptr; float pTot_ = 0;
  std::vector<int16_t> sylIdx_;
  std::vector<int> rootChild_;
  std::unordered_map<char16_t, int> charId_;
  std::unordered_map<char16_t, std::vector<Reading>> read_;
  mutable std::unordered_map<std::u16string, int> wordIdx_;
  void* map_ = nullptr; size_t mapLen_ = 0; void* hFile_ = nullptr; void* hMap_ = nullptr;
};
}  // namespace ss
