#include "../engine/ai_text.h"
#include <cstdio>
using namespace ss;
static int f = 0, ok = 0;
#define CHECK(c, ...) do { if (c) ok++; else { f++; printf("FAIL %d %s  ", __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
int main(int, char** v) {
  JVal j; CHECK(jsonParse("{\"a\":[1,2.5e1,\"\\u4f60\\ud83d\\ude00\\n\"],\"b\":{\"c\":true,\"d\":null}}", &j), "json"); CHECK(j["a"].at(1).num() == 25, "num"); CHECK(j["a"].at(2).str() == "你😀\n", "%s", j["a"].at(2).str().c_str());
  for (const char* bad : {"{", "[1,", "{\"a\":}", "\"abc", "{\"a\" 1}", "", "[[[[", "nul"}) CHECK(!jsonParse(bad, &j), "應拒絕 %s", bad);
  std::string deep(5000, '['); CHECK(!jsonParse(deep, &j), "深度限制");
  AiRequest r; r.text = u"我在考慮 好嗎"; const char16_t* t = r.text.c_str(); for (int i = 0; i < 7; i++) r.cells.push_back({i, i + 1, t[i], t[i] == ' ', false, false, u"ㄅ"});
  for (int k = 0; k < 3; k++) { std::string b = aiBody(AiKind(k), "m\"odel", r, true, true); CHECK(jsonParse(b, &j), "body %d 必須是合法 JSON", k); }
  jsonParse(aiBody(AI_CLAUDE, "claude-haiku-5-5", r, true, true), &j); CHECK(j["thinking"]["type"].str() == "disabled" && j["output_config"]["effort"].str() == "low" && j["temperature"].t == JVal::NUL && j["messages"].a.back()["role"].str() == "user", "claude 參數");
  // Claude 串流：逐位元組餵入
  std::string s = "event: message_start\ndata: {\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":612,\"output_tokens\":1}}}\n\nevent: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\nevent: ping\ndata: {\"type\": \"ping\"}\n\nevent: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"我再考\"}}\n\nevent: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"慮好嗎\\n，晚點\"}}\n\nevent: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"回你\"}}\n\nevent: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"end_turn\"},\"usage\":{\"output_tokens\":21}}\n\nevent: message_stop\ndata: {\"type\":\"message_stop\"}\n\n";
  AiStream a(AI_CLAUDE); bool fd; std::u16string c, n; for (char ch : s) { a.feed(&ch, 1); aiSplit(a.text(), a.finished(), r, &c, &n, &fd); }
  CHECK(a.finished() && a.usage.in == 612 && a.usage.out == 21, "usage"); CHECK(toUtf8(c) == "我再考慮 好嗎", "%s", toUtf8(c).c_str()); CHECK(toUtf8(n) == "，晚點回你", "%s", toUtf8(n).c_str());
  AiStream g(AI_GEMINI); std::string gs = "data: {\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"我再考慮 好嗎\\n\"}],\"role\":\"model\"}}],\"usageMetadata\":{\"promptTokenCount\":500}}\r\n\r\ndata: {\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"？\"}]},\"finishReason\":\"STOP\"}],\"usageMetadata\":{\"promptTokenCount\":500,\"candidatesTokenCount\":12}}\r\n\r\n"; g.feed(gs.data(), gs.size()); CHECK(g.finished() && g.usage.out == 12 && g.text() == "我再考慮 好嗎\n？", "%s", g.text().c_str());
  AiStream o(AI_OPENAI); std::string os = "data: {\"choices\":[{\"delta\":{\"content\":\"好\"}}]}\n\ndata: [DONE]\n\n"; o.feed(os.data(), os.size()); CHECK(o.finished() && o.text() == "好", "openai");
  AiStream e(AI_CLAUDE); std::string es = "event: error\ndata: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}\n\n"; e.feed(es.data(), es.size()); CHECK(e.error().find("Overloaded") != std::string::npos, "err");
  aiSplit("我再考慮好嗎\n我再考慮 好嗎，謝謝", true, r, &c, &n, &fd); CHECK(toUtf8(n) == "，謝謝", "去重複 %s", toUtf8(n).c_str());
  CHECK(aiErrorMessage("{\"error\":{\"code\":429,\"message\":\"quota\"}}") == "quota", "msg"); CHECK(aiErrorMessage("[{\"error\":{\"message\":\"x\"}}]") == "x", "msg2");
  { std::string b1 = aiBody(AI_CLAUDE, "claude-haiku-5-5", r, true, true, false); JVal q; CHECK(jsonParse(b1, &q), "只校正 JSON"); CHECK(b1.find("第二行") == std::string::npos && b1.find("只輸出一行") != std::string::npos, "只校正的提示詞"); CHECK(b1.find("晚點跟你說") == std::string::npos && b1.find("我再考慮一下") != std::string::npos, "範例只留第一行"); CHECK(b1.size() < aiBody(AI_CLAUDE, "claude-haiku-5-5", r, true, true, true).size(), "比較短"); }
  (void)v; printf("AI 解析：通過 %d，失敗 %d\n", ok, f); return f != 0;
}
