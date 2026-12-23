#pragma once
// 注音符號、鍵盤對應與音節編碼（可攜 C++17，Windows / Linux 共用）
#include <cstdint>
#include <string>
#include <vector>

namespace ss {

enum KeyType : uint8_t { K_INI = 1, K_MED = 2, K_FIN = 3, K_TONE = 4, K_END = 5, K_LIT = 6 };

struct Key {
  uint8_t t = 0, v = 0;     // 類別與索引；K_TONE 的 v = 2..5
  char16_t ch = 0;          // K_LIT 的字元
  uint8_t aut = 0;          // 按空白自動補上的標點：1＝本機判斷（看到下一小句可能再改）、2＝AI 看過整句決定的
  bool brk = false;         // 此處必為新音節開頭（游標曾停在這裡）
  bool operator==(const Key& o) const { return t == o.t && v == o.v && ch == o.ch && brk == o.brk; }
  bool operator!=(const Key& o) const { return !(*this == o); }
  bool sym() const { return t >= K_INI && t <= K_FIN; }
  bool toneEnd() const { return t == K_TONE || t == K_END; }
};

inline int sylCode(int i, int m, int f, int t) { return ((i * 4 + m) * 14 + f) * 6 + t; }
struct Syl { uint8_t i, m, f, t; };
inline Syl sylDecode(int c) {
  Syl s; s.t = uint8_t(c % 6); c /= 6; s.f = uint8_t(c % 14); c /= 14; s.m = uint8_t(c % 4); s.i = uint8_t(c / 4); return s;
}

inline char16_t symChar(const Key& k) {
  switch (k.t) {
    case K_INI: return char16_t(0x3105 + k.v - 1);
    case K_FIN: return char16_t(0x311A + k.v - 1);
    case K_MED: return char16_t(0x3127 + k.v - 1);
    case K_TONE: { static const char16_t T[] = {0, 0x02C9, 0x02CA, 0x02C7, 0x02CB, 0x02D9}; return T[k.v]; }
    default: return k.ch;
  }
}

// 注音符號字元 → Key（用於測試與 AI 驗證）
inline bool charToKey(char16_t c, Key* k) {
  *k = Key();
  if (c >= 0x3105 && c <= 0x3119) { k->t = K_INI; k->v = uint8_t(c - 0x3105 + 1); return true; }
  if (c >= 0x311A && c <= 0x3126) { k->t = K_FIN; k->v = uint8_t(c - 0x311A + 1); return true; }
  if (c >= 0x3127 && c <= 0x3129) { k->t = K_MED; k->v = uint8_t(c - 0x3127 + 1); return true; }
  switch (c) {
    case 0x02CA: k->t = K_TONE; k->v = 2; return true;
    case 0x02C7: k->t = K_TONE; k->v = 3; return true;
    case 0x02CB: k->t = K_TONE; k->v = 4; return true;
    case 0x02D9: k->t = K_TONE; k->v = 5; return true;
    case ' ': k->t = K_END; return true;
  }
  return false;
}

enum Layout { LAYOUT_DACHEN = 0, LAYOUT_ETEN = 1 };

// 美式鍵盤字元（未按 Shift）→ 注音鍵
bool layoutKey(Layout lay, char c, Key* out);
// 以一個位元組表示一個鍵（類別 3 位元＋索引 5 位元）；字面字元為 0
inline uint8_t keyCode(const Key& k) { return k.t >= K_INI && k.t <= K_END ? uint8_t(k.t << 5 | (k.v & 31)) : uint8_t(0); }
bool nearKeys(Layout lay, uint8_t a, uint8_t b);      // 兩個注音鍵在鍵盤上是否相鄰
char keyChar(Layout lay, uint8_t code);               // 注音鍵 → 鍵盤字元（沒有則 0；一聲為空白）

std::string toUtf8(const std::u16string& s);
std::u16string toUtf16(const std::string& s);
inline bool isMark(char16_t c) { return c == u'，' || c == u'。' || c == u'？' || c == u'！' || c == u'、' || c == u'；' || c == u'：'; }
inline bool isHan(char16_t c) { return (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF); }
}  // namespace ss
