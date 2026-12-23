#pragma once
// 英文字典：只用來找「字典裡沒有的字」，提醒 AI 多看一眼；不會自己改字
#include <cstdint>
#include <string>
#include <vector>

namespace ss {
class EnWords {
 public:
  bool open(const void* data, size_t size);                  // data/enwords.bin 的內容；記憶體由呼叫者保管
  bool ready() const { return n_ > 0; }
  size_t size() const { return n_; }
  bool has(const std::string& lower) const;                  // 小寫、直式撇號；=friday 是「只有寫成 Friday 才算對」的專有名詞
  // 字典裡沒有的字（保留原本寫法，不重複）。縮寫、型號、人名、網址、程式碼不算；單獨的小寫 i 算
  std::vector<std::string> odd(const std::u16string& text) const;

 private:
  const uint8_t *off_ = nullptr, *body_ = nullptr; size_t len_ = 0; uint32_t n_ = 0, blocks_ = 0;
  uint32_t at(uint32_t b) const { const uint8_t* p = off_ + 4 * size_t(b); return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
};
}  // namespace ss
