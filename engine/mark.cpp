#include "mark.h"
#include "mark_weights.h"
namespace ss {
namespace markf {
int cue(const std::u16string& s) {
  static const char16_t* END[] = {u"嗎", u"呢", u"好不好", u"對不對", u"了沒", u"了沒有", u"是不是", u"可不可以", u"行不行", u"想不想", u"什麼", u"甚麼", u"哪裡", u"哪", u"誰", u"多少", u"幾點", u"多久", u"怎麼辦", u"為什麼", u"怎樣", u"如何", u"幹嘛"};
  static const char16_t* NOT[] = {u"不知", u"知道", u"沒什麼", u"什麼都", u"怎麼都", u"誰都", u"哪都", u"哪裡都", u"無論", u"不管", u"多少都", u"告訴", u"看看", u"研究", u"確認", u"檢查", u"想想", u"不論", u"討論", u"了解", u"瞭解", u"如果", u"在想", u"都可以", u"都行", u"都好", u"隨便", u"跟我說", u"再說"};
  static const char16_t* ASK[] = {u"什麼", u"甚麼", u"怎麼", u"怎樣", u"為何", u"如何", u"哪裡", u"哪個", u"哪一", u"哪些", u"誰", u"會不會", u"能不能", u"可不可以", u"可不可", u"要不要", u"是不是", u"有沒有", u"好不好", u"想不想", u"方不方便", u"幾點", u"多久", u"多少"};
  auto has = [&](const char16_t* w) { return s.find(w) != std::u16string::npos; };
  auto end = [&](const char16_t* w) { std::u16string q = w; return s.size() >= q.size() && s.compare(s.size() - q.size(), q.size(), q) == 0; };
  if (end(u"嗎")) return 1;
  int r = 0; for (auto* w : ASK) if (has(w)) { r = 2; break; }
  for (auto* w : END) if (end(w)) { r = 1; break; }
  if (r) for (auto* w : NOT) if (has(w)) return 3;
  if (r == 2) {                                             // 「你要不要…」「可不可以…」：直接問對方
    static const char16_t* AB[] = {u"要不要", u"能不能", u"會不會", u"可不可以", u"可不可", u"是不是", u"有沒有", u"好不好", u"行不行", u"對不對", u"想不想", u"方不方便"};
    const bool you = !s.empty() && (s[0] == u'你' || s[0] == u'妳' || s[0] == u'您' || s[0] == u'他' || s[0] == u'她' || s[0] == u'它' || s[0] == u'這' || s[0] == u'那');
    for (auto* w : AB) { const size_t p = s.find(w); if (p == 0) return 4; if (p != std::u16string::npos && you) return 5; }
  }
  return r;
}
}  // namespace markf
float askScore(const std::u16string& a) { int z = 0; markf::feats(markf::clean(a), [&](uint32_t k) { z += MARK_W1[k]; }); return float(z) * MARK_SCALE; }
float askScore(const std::u16string& a, const std::u16string& b) { int z = 0; markf::feats2(markf::clean(a), markf::clean(b), [&](uint32_t k) { z += MARK_W2[k]; }); return float(z) * MARK_SCALE; }
// 「嗎」結尾一定是問句；直接問對方的句型（你要不要…、可不可以…）在句尾有九成是問句；其餘看模型。門檻以真實對話語料與日常句選定
static bool ma(const std::u16string& s) { return !s.empty() && s.back() == u'嗎'; }
static bool direct(const std::u16string& s) { const int c = markf::cue(s); return c == 4 || (c == 5 && (s[0] == u'你' || s[0] == u'妳' || s[0] == u'您')); }
bool startsNew(const std::u16string& s) {
  static const char16_t* W[] = {u"我", u"你", u"妳", u"您", u"他", u"她", u"它", u"這", u"那", u"因為", u"但", u"所以", u"如果", u"不然", u"否則", u"然後", u"而且", u"可是", u"不過", u"還是", u"現在", u"今天", u"明天", u"謝謝", u"感謝", u"麻煩", u"請", u"再", u"就", u"都", u"沒", u"不"};
  for (auto* w : W) { const std::u16string q = w; if (s.compare(0, q.size(), q) == 0) return true; }
  return false;
}
bool isAsk(const std::u16string& a) { return ma(a) || (a.size() >= 2 && (direct(a) || askScore(a) > (markf::cue(a) == 3 ? 1.6f : 0.15f))); }
bool isAsk(const std::u16string& a, const std::u16string& b) {
  if (ma(a)) return true;
  if (a.size() < 2) return false;
  const int c = markf::cue(a); const bool polite = b.compare(0, 2, u"謝謝") == 0 || b.compare(0, 2, u"感謝") == 0 || b.compare(0, 2, u"麻煩") == 0;
  if (polite && c && c != 3) return true;                    // 「可不可以幫我看一下？謝謝」
  return askScore(a, b) > (!startsNew(b) ? 0.1f : direct(a) ? -1.f : c && c != 3 ? -0.3f : 0.f);
}
}  // namespace ss
