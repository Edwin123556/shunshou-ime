#pragma once
// AI 請求的組裝與回應解析（可攜；網路層在 server/net）
#include <map>
#include <string>
#include <vector>
#include "composer.h"

namespace ss {
struct JVal {
  enum T { NUL, BOOL, NUM, STR, ARR, OBJ } t = NUL;
  bool b = false; double n = 0; std::string s; std::vector<JVal> a; std::map<std::string, JVal> o;
  const JVal& operator[](const char* k) const { static const JVal z; if (t != OBJ) return z; auto it = o.find(k); return it == o.end() ? z : it->second; }
  const JVal& at(size_t i) const { static const JVal z; return t == ARR && i < a.size() ? a[i] : z; }
  std::string str(const char* d = "") const { return t == STR ? s : std::string(d); }
  double num(double d = 0) const { return t == NUM ? n : d; }
  bool boolean(bool d = false) const { return t == BOOL ? b : d; }
};
bool jsonParse(const std::string& in, JVal* out);
std::string jsonStr(const std::string& utf8);          // 含引號與跳脫

enum AiKind { AI_CLAUDE = 0, AI_GEMINI = 1, AI_OPENAI = 2 };   // 2＝Ollama / LM Studio 等相容端點

std::string aiBody(AiKind kind, const std::string& model, const AiRequest& r, bool sendBefore, bool stream, bool next = true);
std::string aiPingBody(AiKind kind, const std::string& model);  // 測速用

struct AiUsage { long in = 0, out = 0; };
// SSE 增量解析器：餵入位元組，累積文字
class AiStream {
 public:
  explicit AiStream(AiKind k) : k_(k) {}
  void feed(const char* p, size_t n);
  const std::string& text() const { return text_; }
  bool finished() const { return done_; }
  const std::string& error() const { return err_; }
  AiUsage usage;
 private:
  void line(const std::string& l);
  AiKind k_; std::string buf_, text_, err_; bool done_ = false;
};
// 模型輸出 → (校正後文字, 續寫)。firstDone=第一行已完整
void aiSplit(const std::string& text, bool finished, const AiRequest& r, std::u16string* corrected, std::u16string* next, bool* firstDone);
std::string aiErrorMessage(const std::string& body);
}  // namespace ss
