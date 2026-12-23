#include "ai_text.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ss {
// ---------------- JSON ----------------
namespace {
struct P {
  const char* p; const char* e; int depth = 0;
  void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
  bool lit(const char* s) { size_t n = strlen(s); if (size_t(e - p) < n || memcmp(p, s, n)) return false; p += n; return true; }
  static void put(std::string& o, uint32_t u) {
    if (u < 0x80) o += char(u); else if (u < 0x800) { o += char(0xC0 | (u >> 6)); o += char(0x80 | (u & 63)); }
    else if (u < 0x10000) { o += char(0xE0 | (u >> 12)); o += char(0x80 | ((u >> 6) & 63)); o += char(0x80 | (u & 63)); }
    else { o += char(0xF0 | (u >> 18)); o += char(0x80 | ((u >> 12) & 63)); o += char(0x80 | ((u >> 6) & 63)); o += char(0x80 | (u & 63)); }
  }
  bool hex4(uint32_t* u) { if (e - p < 4) return false; uint32_t v = 0; for (int i = 0; i < 4; i++) { char c = *p++; v <<= 4; if (c >= '0' && c <= '9') v |= uint32_t(c - '0'); else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10); else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10); else return false; } *u = v; return true; }
  bool str(std::string* o) {
    if (p >= e || *p != '"') return false;
    p++;
    while (p < e && *p != '"') {
      if (*p == '\\') {
        if (++p >= e) return false;
        char c = *p++;
        switch (c) { case 'n': *o += '\n'; break; case 't': *o += '\t'; break; case 'r': *o += '\r'; break; case 'b': *o += '\b'; break; case 'f': *o += '\f'; break;
          case 'u': { uint32_t u; if (!hex4(&u)) return false; if (u >= 0xD800 && u < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') { p += 2; uint32_t v; if (!hex4(&v)) return false; if (v >= 0xDC00 && v < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00); else { put(*o, 0xFFFD); u = v; } } if (u >= 0xD800 && u < 0xE000) u = 0xFFFD; put(*o, u); break; }
          default: *o += c; }
      } else *o += *p++;
    }
    if (p >= e) return false;
    p++; return true;
  }
  bool val(JVal* v) {
    if (++depth > 64) return false;
    ws(); if (p >= e) return false;
    bool ok = false;
    if (*p == '{') { p++; v->t = JVal::OBJ; ws(); if (p < e && *p == '}') { p++; ok = true; } else while (true) { ws(); std::string k; if (!str(&k)) break; ws(); if (p >= e || *p != ':') break; p++; if (!val(&v->o[k])) break; ws(); if (p < e && *p == ',') { p++; continue; } if (p < e && *p == '}') { p++; ok = true; } break; } }
    else if (*p == '[') { p++; v->t = JVal::ARR; ws(); if (p < e && *p == ']') { p++; ok = true; } else while (true) { v->a.emplace_back(); if (!val(&v->a.back())) break; ws(); if (p < e && *p == ',') { p++; continue; } if (p < e && *p == ']') { p++; ok = true; } break; } }
    else if (*p == '"') { v->t = JVal::STR; ok = str(&v->s); }
    else if (lit("true")) { v->t = JVal::BOOL; v->b = true; ok = true; }
    else if (lit("false")) { v->t = JVal::BOOL; ok = true; }
    else if (lit("null")) ok = true;
    else { std::string t; while (p < e && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9')) && t.size() < 40) t += *p++; char* q; v->n = strtod(t.c_str(), &q); v->t = JVal::NUM; ok = !t.empty() && *q == 0; }
    depth--; return ok;
  }
};
}  // namespace
bool jsonParse(const std::string& in, JVal* out) { P p{in.data(), in.data() + in.size()}; *out = JVal(); if (!p.val(out)) return false; p.ws(); return p.p == p.e; }
std::string jsonStr(const std::string& s) {
  std::string o = "\""; char b[8];
  for (char c : s) { unsigned char u = (unsigned char)c; if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t"; else if (u < 0x20) { snprintf(b, sizeof b, "\\u%04x", u); o += b; } else o += c; }
  return o + "\"";
}

// ---------------- 提示詞 ----------------
static std::string sysText(bool next) {
  std::string s = std::string("你是台灣繁體中文注音輸入法的即時校正") + (next ? "與續寫" : "") + "引擎。使用者用注音打字，本機程式已先選好字，但可能選錯同音字，使用者也可能按錯鍵（按到隔壁鍵、漏按、多按、順序顛倒、ㄓㄗ或ㄣㄥ不分）。\n"
  "你會收到：前文、每個字實際按下的注音（以空格分隔，「~」開頭表示只打了聲母）、目前選字。\n";
  s += next ? "只輸出兩行，不要任何說明、標籤或引號：\n第一行：校正後的整句。" : "只輸出一行：校正後的整句，不要續寫，也不要任何說明、標籤或引號。\n";
  s += "依整句意思找出使用者真正想打的字：修正選錯的同音字（例如 再/在、的/得/地、他/她、做/作）；注音明顯按錯時，改成讀音最接近、意思通順的字。字數要與「目前選字」相同，除非是漏按或多按造成的。不可以改寫、潤飾或換成讀音不相近的字；標點的位置和數量不可增減，但語氣不對時可以換成更合適的標點（例如把 ，換成 ？）；英文、數字、空格原樣保留；沒有錯就照抄。";
  if (next) s += "\n第二行：接在第一行後面，使用者最可能繼續打的內容，2到15個字，延續同樣口吻與台灣用語。句子若已完整，可由標點開始接下一句。完全沒把握就留空。";
  return s;
}
struct Shot { const char* u; const char* a; };
static const Shot SHOTS[] = {
  {"前文：\n注音：ㄨㄛˇ ㄗㄞˋ ㄎㄠˇ ㄌㄩˋ ㄧˊ ㄒㄧㄚˋ\n目前選字：我在考慮一下", "我再考慮一下\n，晚點跟你說"},
  {"前文：明天早上十點要開會，\n注音：ㄑㄧㄥˇ ~ㄉ ㄐㄧㄚ ~ㄓ ㄕˊ ~ㄔ ~ㄒ\n目前選字：請大家中時出現", "請大家準時出席\n，謝謝"},
  {"前文：主管你好，\n注音：ㄨㄛˇ ㄇㄧㄥˊ ㄊㄧㄢ ㄒㄧㄤˇ ㄑㄧㄥˇ ㄐㄨㄚˋ\n目前選字：我明天想請抓", "我明天想請假\n，麻煩您核准"},
  {"前文：\n注音：ㄓㄜˋ ㄍㄜ˙ ㄔㄥˊ ㄕˋ ㄆㄠˇ ㄉㄜ˙ ㄏㄣˇ ㄇㄢˋ\n目前選字：這個城市跑的很慢", "這個程式跑得很慢\n，可以幫我看一下嗎"},
};

static std::string userText(const AiRequest& r, bool sendBefore) {
  std::u16string b = sendBefore ? r.before : std::u16string();
  if (b.size() > 120) b = b.substr(b.size() - 120);
  for (auto& c : b) if (c == '\r' || c == '\n') c = ' ';
  std::string o = "前文：" + toUtf8(b) + "\n";
  if (r.afterCommit) return o + "注音：\n目前選字：";
  o += "注音：";
  for (size_t i = 0; i < r.cells.size(); i++) {
    if (i) o += ' ';
    const auto& c = r.cells[i];
    if (c.lit) o += c.c == ' ' ? std::string("_") : toUtf8(std::u16string(1, c.c)); else o += (c.abbr ? "~" : "") + toUtf8(c.zy);
  }
  return o + "\n目前選字：" + toUtf8(r.text);
}

std::string aiBody(AiKind kind, const std::string& model, const AiRequest& r, bool sendBefore, bool stream, bool next) {
  if (r.afterCommit) next = true;
  std::string u = userText(r, sendBefore), sys = sysText(next);
  auto ans = [&](const char* a) { std::string x = a; return next ? x : x.substr(0, x.find('\n')); };
  if (r.afterCommit) sys += "\n這次注音是空的：第一行請留空，第二行寫出接續前文的內容。";
  int maxTok = int(r.cells.size()) * 3 + 70;
  std::string o;
  if (kind == AI_CLAUDE) {
    o = "{\"model\":" + jsonStr(model) + ",\"max_tokens\":" + std::to_string(maxTok) + ",\"stream\":" + (stream ? "true" : "false");
    if (model.find("haiku-4") == std::string::npos) o += ",\"thinking\":{\"type\":\"disabled\"},\"output_config\":{\"effort\":\"low\"}";
    o += ",\"system\":" + jsonStr(sys) + ",\"messages\":[";
    for (auto& s : SHOTS) o += "{\"role\":\"user\",\"content\":" + jsonStr(s.u) + "},{\"role\":\"assistant\",\"content\":" + jsonStr(ans(s.a)) + "},";
    o += "{\"role\":\"user\",\"content\":" + jsonStr(u) + "}]}";
  } else if (kind == AI_GEMINI) {
    o = "{\"systemInstruction\":{\"parts\":[{\"text\":" + jsonStr(sys) + "}]},\"contents\":[";
    for (auto& s : SHOTS) o += "{\"role\":\"user\",\"parts\":[{\"text\":" + jsonStr(s.u) + "}]},{\"role\":\"model\",\"parts\":[{\"text\":" + jsonStr(ans(s.a)) + "}]},";
    o += "{\"role\":\"user\",\"parts\":[{\"text\":" + jsonStr(u) + "}]}],\"generationConfig\":{\"maxOutputTokens\":" + std::to_string(maxTok + 60) + (model.find("flash-lite") == std::string::npos ? ",\"thinkingConfig\":{\"thinkingLevel\":\"MINIMAL\"}" : "") + "}}";   // flash-lite 預設就是 MINIMAL
  } else {
    o = "{\"model\":" + jsonStr(model) + ",\"max_tokens\":" + std::to_string(maxTok) + ",\"stream\":" + (stream ? "true" : "false") + ",\"temperature\":0.2,\"messages\":[{\"role\":\"system\",\"content\":" + jsonStr(sys) + "},";
    for (auto& s : SHOTS) o += "{\"role\":\"user\",\"content\":" + jsonStr(s.u) + "},{\"role\":\"assistant\",\"content\":" + jsonStr(ans(s.a)) + "},";
    o += "{\"role\":\"user\",\"content\":" + jsonStr(u) + "}]}";
  }
  return o;
}

std::string aiPingBody(AiKind kind, const std::string& model) {
  AiRequest r; r.before = u"剛剛塞在高速公路上，"; r.text = u"我會完一點到公司";
  const char16_t* z[] = {u"ㄨㄛˇ", u"ㄏㄨㄟˋ", u"ㄨㄢˇ", u"ㄧˋ", u"ㄉㄧㄢˇ", u"ㄉㄠˋ", u"ㄍㄨㄥ", u"ㄙ"};
  for (int i = 0; i < 8; i++) { AiRequest::Cell c{i, i + 1, r.text[size_t(i)], false, false, false, z[i]}; r.cells.push_back(c); }
  return aiBody(kind, model, r, true, true);
}

// ---------------- 串流 ----------------
void AiStream::feed(const char* p, size_t n) {
  buf_.append(p, n);
  size_t a = 0;
  while (true) { size_t q = buf_.find('\n', a); if (q == std::string::npos) break; std::string l = buf_.substr(a, q - a); if (!l.empty() && l.back() == '\r') l.pop_back(); line(l); a = q + 1; }
  buf_.erase(0, a);
  if (buf_.size() > (1u << 20)) buf_.clear();
}

void AiStream::line(const std::string& l) {
  if (l.compare(0, 5, "data:") != 0) return;
  size_t a = 5; while (a < l.size() && l[a] == ' ') a++;
  std::string d = l.substr(a);
  if (d == "[DONE]") { done_ = true; return; }
  JVal v; if (!jsonParse(d, &v)) return;
  if (v["error"].t == JVal::OBJ) { err_ = v["error"]["type"].str() + " " + v["error"]["message"].str(); done_ = true; return; }
  if (k_ == AI_CLAUDE) {
    std::string t = v["type"].str();
    if (t == "message_start") { const JVal& u = v["message"]["usage"]; usage.in = long(u["input_tokens"].num() + u["cache_creation_input_tokens"].num() + 0.1 * u["cache_read_input_tokens"].num()); usage.out = long(u["output_tokens"].num()); }
    else if (t == "content_block_delta") { if (v["delta"]["type"].str() == "text_delta") text_ += v["delta"]["text"].str(); }
    else if (t == "message_delta") { if (v["usage"]["output_tokens"].t == JVal::NUM) usage.out = long(v["usage"]["output_tokens"].num()); if (v["delta"]["stop_reason"].str() == "refusal") { err_ = "refusal"; } }
    else if (t == "message_stop") done_ = true;
  } else if (k_ == AI_GEMINI) {
    const JVal& c = v["candidates"].at(0);
    for (auto& p : c["content"]["parts"].a) if (!p["thought"].boolean()) text_ += p["text"].str();
    const JVal& u = v["usageMetadata"]; if (u.t == JVal::OBJ) { usage.in = long(u["promptTokenCount"].num()); usage.out = long(u["candidatesTokenCount"].num() + u["thoughtsTokenCount"].num()); }
    if (c["finishReason"].t == JVal::STR) done_ = true;
  } else {
    text_ += v["choices"].at(0)["delta"]["content"].str();
    const JVal& u = v["usage"]; if (u.t == JVal::OBJ) { usage.in = long(u["prompt_tokens"].num()); usage.out = long(u["completion_tokens"].num()); }
    if (v["choices"].at(0)["finish_reason"].t == JVal::STR) done_ = true;
  }
}

static std::u16string trimLine(std::u16string s) {
  static const char16_t* PRE[] = {u"第一行：", u"第1行：", u"第二行：", u"第2行：", u"校正：", u"續寫：", u"目前選字："};
  for (auto* p : PRE) { std::u16string q = p; if (s.compare(0, q.size(), q) == 0) s = s.substr(q.size()); }
  while (!s.empty() && (s.back() == '\r' || s.back() == '\t')) s.pop_back();
  return s;
}

void aiSplit(const std::string& text, bool finished, const AiRequest& r, std::u16string* corr, std::u16string* next, bool* firstDone) {
  // 串流中尾端可能是半個 UTF-8 字，先去掉
  std::string t = text;
  if (!finished) { size_t n = t.size(), k = 0; while (k < 4 && k < n && (((unsigned char)t[n - 1 - k]) & 0xC0) == 0x80) k++; if (k < n) { unsigned char c = (unsigned char)t[n - 1 - k]; size_t need = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; if (need > k + 1) t.resize(n - 1 - k); } }
  size_t q = t.find('\n');
  *firstDone = q != std::string::npos || finished;
  std::u16string a = trimLine(toUtf16(t.substr(0, q))), b;
  if (q != std::string::npos) { size_t z = q + 1; while (z < t.size() && t[z] == '\n') z++; size_t e = t.find('\n', z); b = trimLine(toUtf16(t.substr(z, e == std::string::npos ? e : e - z))); }
  if (r.afterCommit) { if (b.empty() && !a.empty()) b = a; corr->clear(); *next = b; return; }
  // 空格數不同時，依原本的位置補回
  if (a.size() != r.cells.size()) {
    std::u16string s; for (char16_t c : a) if (c != ' ' && c != u'_') s += c;
    size_t ns = 0; for (auto& c : r.cells) if (!(c.lit && c.c == ' ')) ns++;
    if (s.size() == ns) { a.clear(); size_t k = 0; for (auto& c : r.cells) a += (c.lit && c.c == ' ') ? u' ' : s[k++]; }
    else if (s.size() > ns && b.empty() && finished) {      // 兩行黏成一行：開頭完全對得上就拆開
      std::u16string h = s.substr(0, ns); a.clear(); size_t k = 0; for (auto& c : r.cells) a += (c.lit && c.c == ' ') ? u' ' : h[k++]; b = s.substr(ns);
    }
  }
  // 續寫若重複了第一行，去掉重複
  if (!b.empty() && b.size() > a.size() && a.size() >= 2 && b.compare(0, a.size(), a) == 0) b = b.substr(a.size());
  while (!b.empty() && b[0] == ' ' && (a.empty() || a.back() == ' ')) b.erase(0, 1);
  // 標點不重複
  if (!b.empty() && !a.empty() && !isHan(a.back()) && a.back() == b[0]) b.erase(0, 1);
  if (b.size() > 24) b.resize(24);
  *corr = a; *next = b;
}

std::string aiErrorMessage(const std::string& body) {
  JVal v; if (!jsonParse(body, &v)) return body.substr(0, 200);
  const JVal& e = v.t == JVal::ARR ? v.at(0)["error"] : v["error"];
  std::string m = e["message"].str(); return m.empty() ? body.substr(0, 200) : m;
}
}  // namespace ss
