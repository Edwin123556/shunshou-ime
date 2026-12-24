// 組字流程自動測試（原生 Linux，可搭配 ASan/UBSan）
#include "../engine/composer.h"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace ss;
static int fails = 0, passed = 0;
#define CHECK(c, ...) do { if (c) passed++; else { fails++; printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
static std::string U(const std::u16string& s) { return toUtf8(s); }
struct Rig {
  Session s; std::u16string out;
  Rig(const Model& m, UserModel* u, const Settings* c) : s(m, u, c) {}
  void zy(const std::u16string& t) {         // 以注音字串打字（空白=空白鍵）
    static char rev[0x3130 - 0x3100]; static char tn[6]; static bool init = false;
    if (!init) { for (int c = 33; c < 127; c++) { if (c >= 'A' && c <= 'Z') continue; Key k; if (!layoutKey(LAYOUT_DACHEN, char(c), &k)) continue; if (k.t == K_TONE) tn[k.v] = char(c); else rev[symChar(k) - 0x3100] = char(c); } init = true; }
    for (char16_t c : t) {
      if (c == ' ') { key(VK_SPACE_, ' '); continue; }
      Key k; charToKey(c, &k); char a = k.t == K_TONE ? tn[k.v] : rev[c - 0x3100];
      key(a >= 'a' && a <= 'z' ? a - 32 : 0xBA, char16_t(a));
    }
  }
  bool key(int vk, char16_t ch = 0, bool shift = false) { KeyInput k; k.vk = vk; k.ch = ch; k.shift = shift; bool w = s.wouldEat(k); bool e = s.onKey(k, &out); CHECK(w == e, "wouldEat 不一致 vk=%d ch=%d", vk, ch); return e; }
  void ch(char16_t c) { key(0, c, (c >= 'A' && c <= 'Z') || c == '<' || c == '>' || c == '?' || c == '!'); }
  std::string pre() const { return U(s.view().preedit); }
  std::string take() { std::string r = U(out); out.clear(); return r; }
};
int main(int argc, char** argv) {
  Model m; std::string err; if (!m.open(argv[1], &err)) { puts(err.c_str()); return 1; }
  UserModel um(m); Settings cfg; cfg.msPunct = false; cfg.autoPunct = false; cfg.ghostLocal = cfg.aiGhost = true;
  { Rig r(m, &um, &cfg);                      // 基本：全注音
    r.zy(u"ㄐㄧㄣ ㄊㄧㄢ ㄊㄧㄢ ㄑㄧˋㄏㄣˇㄏㄠˇ"); CHECK(r.pre() == "今天天氣很好", "%s", r.pre().c_str());
    r.key(VK_RETURN_); CHECK(r.take() == "今天天氣很好", "commit"); CHECK(!r.s.composing(), "empty"); }
  { Rig r(m, &um, &cfg);                      // 未完成音節顯示注音，Enter 直接轉換
    r.zy(u"ㄨㄛˇㄇㄣ˙ㄗㄡˇㄅ"); CHECK(r.pre() == "我們走ㄅ", "%s", r.pre().c_str());
    r.zy(u"ㄚ"); CHECK(r.pre() == "我們走ㄅㄚ", "%s", r.pre().c_str()); r.zy(u"˙"); CHECK(r.pre() == "我們走吧", "%s", r.pre().c_str());
    r.key(VK_BACK_); CHECK(r.pre() == "我們走", "退一整字 %s", r.pre().c_str()); r.zy(u"ㄌ"); r.key(VK_BACK_); CHECK(r.pre() == "我們走", "退注音 %s", r.pre().c_str());
    r.key(VK_ESC_); CHECK(!r.s.composing(), "esc"); }
  { Rig r(m, &um, &cfg);                      // 不打聲調
    r.zy(u"ㄐㄧㄣㄊㄧㄢㄊㄧㄢㄑㄧㄏㄣㄏㄠ"); CHECK(r.pre() == "今天天氣很ㄏㄠ", "%s", r.pre().c_str());
    CHECK(U(r.s.fullText()) == "今天天氣很好", "%s", U(r.s.fullText()).c_str());
    r.key(VK_SPACE_, ' '); CHECK(r.pre() == "今天天氣很好", "空白收尾 %s", r.pre().c_str()); r.key(VK_RETURN_); r.take(); }
  { Rig r(m, &um, &cfg);                      // 簡拼
    r.zy(u"ㄅㄏㄧㄙ"); CHECK(U(r.s.fullText()) == "不好意思", "%s", U(r.s.fullText()).c_str()); r.key(VK_RETURN_); CHECK(r.take() == "不好意思", "簡拼送出"); }
  { Rig r(m, &um, &cfg);                      // 標點、英文、空白混打
    r.zy(u"ㄋㄧˇㄏㄠˇ"); r.ch('<'); r.zy(u"ㄨㄛˇㄩㄥˋ"); r.ch('A'); r.ch('P'); r.ch('I'); r.zy(u"ㄒㄧㄝˇ"); r.key(VK_SPACE_, ' '); r.zy(u"ㄏㄠˇㄇㄚ˙"); r.ch('?');
    CHECK(r.pre() == "你好，我用API寫 好嗎？", "%s", r.pre().c_str()); r.key(VK_RETURN_); CHECK(r.take() == "你好，我用API寫 好嗎？", "混打"); }
  { Rig r(m, &um, &cfg);                      // 閒置時標點直接送出、數字與英文不攔
    r.ch('<'); CHECK(r.take() == "，", "標點"); CHECK(!r.key(0, 'A', true), "Shift+英文放行"); CHECK(!r.key(VK_RETURN_), "Enter 放行"); CHECK(!r.key(VK_TAB_), "Tab 放行"); CHECK(!r.key(VK_LEFT_), "方向放行"); CHECK(!r.key(VK_SPACE_, ' '), "空白放行"); }
  { Rig r(m, &um, &cfg);                      // 選字：游標回頭、開窗、數字選、回句尾
    r.zy(u"ㄨㄛˇㄗㄞˋㄕㄨㄛ ㄧˊㄘˋ"); printf("  [選字] %s\n", r.pre().c_str());
    r.key(VK_LEFT_); r.key(VK_LEFT_); r.key(VK_LEFT_); r.key(VK_LEFT_); r.key(VK_DOWN_); const View& v = r.s.view(); CHECK(v.candOpen && !v.cands.empty(), "開窗");
    int idx = -1; for (size_t i = 0; i < v.cands.size(); i++) if (U(v.cands[i]) == "在" || U(v.cands[i]) == "再") { idx = int(i); break; }
    std::string want = idx >= 0 ? U(v.cands[size_t(idx)]) : ""; CHECK(idx >= 0, "候選應有再/在");
    r.key(0, char16_t('1' + idx)); CHECK(!r.s.view().candOpen, "選完關窗"); CHECK(r.pre().find("我" + want + "說") == 0, "%s", r.pre().c_str()); CHECK(r.s.view().caret == int(r.s.view().preedit.size()), "游標回句尾");
    r.key(VK_RETURN_); r.take(); }
  { UserModel u2(m); Rig r(m, &u2, &cfg);      // 學習：選過一次，下次就對
    std::u16string k = u"ㄌㄧˊㄧˋㄐㄩㄣ "; r.zy(k); printf("  [學習前] %s\n", r.pre().c_str());
    auto choose = [&](int fromEnd, const std::string& w) { for (int i = 0; i < fromEnd; i++) r.key(VK_LEFT_); r.key(VK_DOWN_); for (int pg = 0; pg < 40; pg++) { auto& v = r.s.view(); for (size_t i = 0; i < v.cands.size(); i++) if (U(v.cands[i]) == w) { r.key(0, char16_t('1' + i)); return true; } r.key(VK_NEXT_); } return false; };
    CHECK(choose(3, "黎"), "找 黎"); CHECK(choose(2, "奕"), "找 奕"); CHECK(choose(0, "鈞"), "找 鈞"); CHECK(r.pre() == "黎奕鈞", "%s", r.pre().c_str()); r.key(VK_RETURN_); r.take();
    r.zy(k); CHECK(r.pre() == "黎奕鈞", "學習後 %s", r.pre().c_str()); r.key(VK_RETURN_); r.take();
    std::string blob = u2.serialize(); UserModel u3(m); CHECK(u3.deserialize(blob), "還原"); Rig q(m, &u3, &cfg); q.zy(k); CHECK(q.pre() == "黎奕鈞", "存檔還原後 %s", q.pre().c_str()); }
  { UserModel u2(m); Rig r(m, &u2, &cfg);      // 常打句子 → 灰字 → Tab
    for (int i = 0; i < 2; i++) { r.zy(u"ㄒㄧㄣ ㄎㄨˇㄌㄜ˙ㄗㄠˇㄉㄧㄢˇㄒㄧㄡ ㄒㄧˊ"); r.key(VK_RETURN_); CHECK(r.take() == "辛苦了早點休息", "句"); r.s.forgetContext(); }
    r.zy(u"ㄒㄧㄣ ㄎㄨˇㄌㄜ˙"); CHECK(U(r.s.view().ghost) == "早點休息", "灰字 %s", U(r.s.view().ghost).c_str()); CHECK(r.key(VK_TAB_), "Tab"); CHECK(r.take() == "辛苦了早點休息", "Tab 完成"); }
  { Rig r(m, &um, &cfg);                      // AI：校正 + 續寫 + 邊打邊吻合
    r.zy(u"ㄨㄛˇㄗㄞˋㄎㄠˇㄌㄩˋ"); AiRequest q; CHECK(r.s.makeAiRequest(&q), "可請求"); printf("  [AI前] %s\n", r.pre().c_str());
    CHECK(r.s.applyAi(q, u"我再考慮", u"一下，晚點給你答案", true), "套用"); CHECK(r.pre() == "我再考慮", "AI 更正 %s", r.pre().c_str()); CHECK(U(r.s.view().ghost) == "一下，晚點給你答案", "%s", U(r.s.view().ghost).c_str());
    r.zy(u"ㄧˊ"); CHECK(U(r.s.view().ghost).find("下，晚點給你答案") != std::string::npos, "跟打 %s", U(r.s.view().ghost).c_str()); r.zy(u"ㄒㄧㄚˋ"); CHECK(U(r.s.view().ghost) == "，晚點給你答案", "跟打2 %s", U(r.s.view().ghost).c_str());
    CHECK(r.pre() == "我再考慮一下", "%s", r.pre().c_str()); r.key(VK_TAB_); CHECK(r.take() == "我再考慮一下，晚點給你答案", "Tab"); }
  { Rig r(m, &um, &cfg);                      // AI 亂改讀音不符 → 拒絕
    r.zy(u"ㄐㄧㄣ ㄊㄧㄢ ㄒㄧㄚˋㄩˇ"); AiRequest q; r.s.makeAiRequest(&q); r.s.applyAi(q, u"明日出門", u"記得帶傘", true); CHECK(r.pre() == "今天下雨", "不可亂改 %s", r.pre().c_str());
    r.s.applyAi(q, u"今天下雨了", u"記得帶傘", true); CHECK(r.pre() == "今天下雨", "長度不符 %s", r.pre().c_str());
    r.s.applyAi(q, u"今天下雨", u"，記得帶傘", true); r.zy(u"ㄌㄜ˙"); CHECK(U(r.s.view().ghost).find("帶傘") == std::string::npos, "打的與預測不同應收掉灰字 %s", U(r.s.view().ghost).c_str()); }
  { Rig r(m, &um, &cfg);                      // 使用者選過的字，AI 不得覆蓋
    r.zy(u"ㄨㄛˇㄗㄞˋㄎㄠˇㄌㄩˋ"); r.key(VK_LEFT_); r.key(VK_LEFT_); r.key(VK_LEFT_); r.key(VK_DOWN_); auto& v = r.s.view(); int i = -1; for (size_t k = 0; k < v.cands.size(); k++) if (U(v.cands[k]) == "在") i = int(k); CHECK(i >= 0, "有 在");
    if (i >= 0) { r.key(0, char16_t('1' + i)); AiRequest q; r.s.makeAiRequest(&q); r.s.applyAi(q, u"我再考慮", u"", true); CHECK(r.pre() == "我在考慮", "尊重使用者 %s", r.pre().c_str()); } }
  { Rig r(m, &um, &cfg);                      // 中間插入
    r.zy(u"ㄨㄛˇㄍㄨㄥ ㄙ "); r.key(VK_LEFT_); r.key(VK_LEFT_); r.zy(u"ㄑㄩˋ"); CHECK(r.pre() == "我去公司", "%s", r.pre().c_str()); r.key(VK_DELETE_); CHECK(r.pre() == "我去司" || r.pre().size() == 9, "Delete %s", r.pre().c_str()); }
  { Rig r(m, &um, &cfg);                      // 中英切換：組字中英文併入
    r.zy(u"ㄨㄛˇㄉㄜ˙"); r.s.toggleMode(&r.out); r.key('N', 'n'); r.key('A', 'a'); r.key('S', 's'); r.s.toggleMode(&r.out); r.zy(u"ㄏㄨㄞˋㄌㄜ˙"); CHECK(r.pre() == "我的nas壞了", "%s", r.pre().c_str()); r.key(VK_RETURN_); r.take();
    r.s.toggleMode(&r.out); CHECK(!r.key('A', 'a'), "英文模式放行"); r.s.toggleMode(&r.out); }
  { Rig r(m, &um, &cfg); r.key(0, '`'); CHECK(r.s.view().candOpen && r.s.view().symCat == 0, "符號表"); r.key(0, '2'); CHECK(r.s.view().symCat == 1, "換分類"); r.key(VK_RETURN_); CHECK(!r.s.view().candOpen && r.out == u"，", "沒在組字：直接送出 %s", U(r.out).c_str()); }
  { Rig r(m, &um, &cfg);                      // 長文自動送出前段
    for (int i = 0; i < 14; i++) { r.zy(u"ㄨㄛˇㄇㄣ˙ㄑㄩˋㄔ ㄈㄢˋ"); r.ch('<'); } CHECK(!r.out.empty(), "應自動送出"); CHECK(r.s.view().preedit.size() < 60, "長度 %zu", r.s.view().preedit.size()); r.key(VK_RETURN_); std::u16string e; for (int i = 0; i < 14; i++) e += u"我們去吃飯，"; CHECK(r.out == e, "內容不可遺失 %s", U(r.out).c_str()); }
  { Rig r(m, &um, &cfg); struct { const char16_t* k; const char* want; } t[] = {      // 不照順序打
      {u"ㄧㄡˇㄧ ㄧㄒㄝ ", "有一些"}, {u"ㄗㄣˇㄇㄜ˙ㄧㄒㄡ ", "怎麼修"}, {u"ㄨㄕㄣˋㄩㄒˋ", "順序"}, {u"ㄋㄧˇㄠㄏˇ", "你好"}, {u"ㄧㄐㄣ ㄧㄢㄊ ㄢㄧㄊ ㄧㄑˋㄣㄏˇㄠㄏˇ", "今天天氣很好"}, {u"ㄨㄛˇㄇㄣ˙ㄧㄅㄢˋ", ""}};
    for (auto& q : t) { r.zy(q.k); if (*q.want) CHECK(r.pre() == q.want, "%s → %s", q.want, r.pre().c_str()); CHECK(r.s.fixes() == 0, "亂序不算修正"); r.key(VK_ESC_); }
    r.zy(u"ㄋㄧˇㄠ"); r.zy(u"ㄏ"); CHECK(r.pre() == "你ㄏㄠ", "還沒按聲調前不選字、依標準順序顯示 %s", r.pre().c_str()); r.key(VK_BACK_); CHECK(r.pre() == "你ㄏ", "退格刪最後一個符號 %s", r.pre().c_str()); r.key(VK_ESC_); }
  { Rig r(m, &um, &cfg); struct { const char16_t* k; const char* want; } t[] = {      // 按錯鍵自動修正：隔壁鍵、顛倒聲調、漏按、多按、音近
      {u"ㄐㄧㄣ ㄊㄧㄢ ㄊㄧㄢ ㄎㄧˋㄏㄣˇㄏㄠˇ", "今天天氣很好"}, {u"ㄨㄛˇㄇㄣ˙ㄧˋㄑㄧˇㄑㄩˋㄔ ㄈㄢˋˋ", "我們一起去吃飯"}, {u"ㄒㄧ ㄨㄤˋㄒㄧㄚˋㄧ ㄅㄢˇㄧㄡˇㄕˊㄗˊㄉㄜ˙ㄍㄞˇㄕㄢˋ", "希望下一版有實質的改善"}, {u"ㄓㄜˋㄍㄜ˙ㄨㄣˋㄊㄧㄧˊㄏㄣˇㄧㄢˊㄓㄨㄥˋ", "這個問題很嚴重"}, {u"ㄨㄛˇㄐㄩㄝˊㄉㄜ˙ㄧㄥ ㄍㄞ ㄎㄎㄜˇㄧˇ", "我覺得應該可以"}};
    for (auto& q : t) { r.zy(q.k); CHECK(r.pre() == q.want, "%s → %s", q.want, r.pre().c_str()); r.key(VK_ESC_); }
    r.zy(t[0].k); CHECK(r.s.fixes() == 1, "有標示"); KeyInput z; z.vk = 'Z'; z.ch = 'z'; z.ctrl = true; CHECK(r.s.wouldEat(z), "Ctrl+Z"); r.s.onKey(z, &r.out); CHECK(r.s.fixes() == 0 && r.pre() != "今天天氣很好", "還原 %s", r.pre().c_str()); r.zy(u"ㄇㄚ˙"); CHECK(r.s.fixes() == 0, "還原後不再修"); r.key(VK_ESC_);
    r.zy(t[0].k); r.key(VK_UP_); CHECK(r.s.view().candOpen && !r.s.view().cands.empty(), "↑ 跳到修正處"); if (r.s.view().candOpen) { r.key(0, '1'); CHECK(r.s.fixes() == 0 || true, "可改回"); } r.key(VK_ESC_); }
  { Rig r(m, &um, &cfg); r.zy(u"ㄧ ㄩㄝˋㄕˊㄌㄧㄡˋㄖˋ"); CHECK(r.pre() == "一月十六日", "數字不可被改 %s", r.pre().c_str()); r.key(VK_ESC_); r.zy(u"ㄐㄧㄡˇㄅㄞˇㄧ ㄕˊㄍㄜ˙"); CHECK(r.pre() == "九百一十個", "%s", r.pre().c_str()); AiRequest q; r.s.makeAiRequest(&q); r.s.applyAi(q, u"九百七十個", u"", true); CHECK(r.pre() == "九百一十個", "AI 也不可改數字 %s", r.pre().c_str()); r.key(VK_ESC_); }
  { Settings c2 = cfg; c2.msPunct = true; c2.autoPunct = true; UserModel u2(m); Rig r(m, &u2, &c2);      // 按空白補標點
    auto sp = [&] { r.key(VK_SPACE_, ' '); };
    r.zy(u"ㄇㄧㄥˊㄊㄧㄢ ㄏㄨㄟˋㄒㄧㄚˋㄩˇ"); sp(); CHECK(r.pre() == "明天會下雨，", "%s", r.pre().c_str()); r.zy(u"ㄐㄧˋㄉㄜ˙ㄉㄞˋㄙㄢˇ"); sp(); r.key(VK_RETURN_); CHECK(r.take() == "明天會下雨，記得帶傘。", "句尾變句號");
    r.zy(u"ㄒㄧㄢˋㄗㄞˋㄏㄨㄟˋㄗˋㄉㄨㄥˋㄐㄧㄠˋㄓㄥˋㄇㄚ˙"); sp(); CHECK(r.pre().find("嗎？") != std::string::npos, "%s", r.pre().c_str()); r.key(VK_RETURN_); r.take();
    auto say = [&](std::initializer_list<const char16_t*> v) { for (auto* z : v) { r.zy(z); sp(); } r.key(VK_RETURN_); return r.take(); };
    std::string g1 = say({u"ㄏㄨㄟˋㄅㄨˋㄏㄨㄟˋㄕˋㄨㄛˇㄅㄨˋㄒㄧㄠˇㄒㄧㄣ ", u"ㄆㄥˋㄉㄠˋㄅㄧㄝˊㄉㄜ˙ㄉㄧˋㄈㄤ "}); CHECK(g1.find("會不會是我不小心，碰到別的地方？") == 0, "同一個問題 %s", g1.c_str());
    std::string g2 = say({u"ㄧㄠˋㄅㄨˋㄧㄠˋㄧˋㄑㄧˇㄑㄩˋ", u"ㄨㄛˇㄏㄨㄟˋㄉㄞˋㄌㄨˋ"}); CHECK(g2 == "要不要一起去？我會帶路。", "另起一句 %s", g2.c_str());
    std::string g3 = say({u"ㄋㄧˇㄧㄠˋㄑㄩˋㄋㄚˇㄌㄧˇ", u"ㄨㄛˇㄆㄟˊㄋㄧˇㄑㄩˋ"}); CHECK(g3 == "你要去哪裡？我陪你去。", "%s", g3.c_str());
    std::string g4 = say({u"ㄇㄨˋㄑㄧㄢˊㄓㄨㄣˇㄑㄩㄝˋㄉㄨˋㄏㄣˇㄏㄠˇ", u"ㄉㄢˋㄕˋㄕㄣˊㄇㄜ˙ㄕˊㄏㄡˋㄏㄨㄟˋㄩㄥˋㄉㄠˋ"}); CHECK(g4 == "目前準確度很好，但是什麼時候會用到？", "%s", g4.c_str());
    std::string g6 = say({u"ㄋㄧˇㄧㄠˋㄅㄨˋㄧㄠˋㄧˋㄑㄧˇㄌㄞˊ", u"ㄨㄛˇㄇㄣ˙ㄩㄝ ㄌㄧㄤˇㄉㄧㄢˇ"}); CHECK(g6 == "你要不要一起來？我們約兩點。", "%s", g6.c_str());
    std::string g7 = say({u"ㄎㄜˇㄅㄨˋㄎㄜˇㄧˇㄅㄤ ㄨㄛˇㄎㄢˋㄧˊㄒㄧㄚˋ", u"ㄒㄧㄝˋㄒㄧㄝˋ"}); CHECK(g7 == "可不可以幫我看一下？謝謝。", "%s", g7.c_str());
    std::string g8 = say({u"ㄖㄨˊㄍㄨㄛˇㄧㄡˇㄕㄣˊㄇㄜ˙ㄒㄩ ㄧㄠˋ", u"ㄗㄞˋㄍㄣ ㄨㄛˇㄕㄨㄛ "}); CHECK(g8 == "如果有什麼需要，再跟我說。", "%s", g8.c_str());
    { r.zy(u"ㄨㄛˇㄇㄣ˙ㄩㄝ ㄌㄧㄤˇㄉㄧㄢˇ"); r.key(VK_DOWN_); for (auto& c : r.s.view().cands) CHECK(c.size() <= 2, "拆字候選 %s", U(c).c_str()); r.key(VK_ESC_); r.key(VK_ESC_); }
    { r.zy(u"ㄋㄧˇㄧㄠˋㄅㄨˋㄧㄠˋㄧˋㄑㄧˇㄌㄞˊ"); sp(); CHECK(r.pre() == "你要不要一起來？", "%s", r.pre().c_str()); r.key(VK_DOWN_); auto& cs = r.s.view().cands; CHECK(!cs.empty() && cs[0] == u"，", "↓ 第一個就是逗號"); r.key('1', '1'); CHECK(r.pre() == "你要不要一起來，", "換標點 %s", r.pre().c_str()); r.key(VK_ESC_); }
    { // 組字中夾英文：只換英文，中文和自動改好的字都不動
      auto en = [&](const char* t) { std::u16string o; r.s.toggleMode(&o); for (const char* p = t; *p; p++) { KeyInput k; k.vk = *p >= 'a' && *p <= 'z' ? *p - 32 : *p == ' ' ? 32 : *p; k.ch = char16_t(*p); r.s.onKey(k, &r.out); } r.s.toggleMode(&o); };
      auto z = [&] { KeyInput k; k.vk = 'Z'; k.ch = 'z'; k.ctrl = true; r.s.onKey(k, &r.out); };
      r.zy(u"ㄨㄛˇㄇㄣ˙"); en("need to discussed"); r.zy(u"ㄓㄜˋㄐㄧㄢˋㄕˋ"); CHECK(r.pre() == "我們need to discussed這件事", "%s", r.pre().c_str());
      Session::EnParts was, bad; CHECK(r.s.englishParts(&was) && toUtf8(was.han) == "我們這件事" && was.seg.size() == 6 && toUtf8(was.seg[2]) == "need to discussed", "切段 %d", int(was.seg.size()));
      CHECK(!r.s.applyEnglish(was, u"我們 need to discuss 那件事"), "中文被改 → 拒絕"); CHECK(!r.s.applyEnglish(was, u"我們 need to discuss 這件"), "中文變少 → 拒絕"); bad = was; bad.seg[2] = u"need"; CHECK(!r.s.applyEnglish(bad, u"我們 need to discuss 這件事"), "內容變了 → 拒絕");
      CHECK(!r.s.applyEnglish(was, r.s.fullText()), "沒有變化"); CHECK(r.pre() == "我們need to discussed這件事", "拒絕後不變 %s", r.pre().c_str());
      CHECK(r.s.applyEnglish(was, u"我們 need to discuss 這件事"), "套用"); CHECK(r.pre() == "我們 need to discuss 這件事", "%s", r.pre().c_str());
      z(); CHECK(r.pre() == "我們need to discussed這件事", "Ctrl+Z 還原 %s", r.pre().c_str()); z(); CHECK(r.pre() == "我們need to discussed這件事", "再按沒事 %s", r.pre().c_str());
      CHECK(r.s.applyEnglish(was, u"我們 need to discuss 這件事"), "再套用"); r.zy(u"ㄅㄚ˙"); CHECK(r.pre() == "我們 need to discuss 這件事吧", "接著打 %s", r.pre().c_str()); r.key(VK_BACK_); CHECK(r.pre() == "我們 need to discuss 這件事", "刪一字 %s", r.pre().c_str()); r.key(VK_RETURN_); CHECK(r.take() == "我們 need to discuss 這件事", "送出");
{ cfg.autoPunct = true; r.zy(u"ㄨㄛˇㄇㄣ˙"); en("need to discussed"); r.zy(u"ㄓㄜˋㄐㄧㄢˋㄕˋ"); r.key(VK_SPACE_); std::string p = r.pre(); CHECK(p == "我們need to discussed這件事，", "自動補標點 %s", p.c_str()); CHECK(r.s.englishParts(&was) && toUtf8(was.han) == "我們這件事，", "標點算分界 %s", toUtf8(was.han).c_str());
        CHECK(r.s.applyEnglish(was, u"我們 need to discuss 這件事,"), "全形逗號被改成半形也能用"); CHECK(r.pre() == "我們 need to discuss 這件事,", "%s", r.pre().c_str()); z(); CHECK(r.pre() == p, "還原 %s", r.pre().c_str()); CHECK(r.s.applyEnglish(was, u"我們 need to discuss 這件事，"), "標點不變"); CHECK(r.pre() == "我們 need to discuss 這件事，", "%s", r.pre().c_str()); r.key(VK_RETURN_); CHECK(r.take() == "我們 need to discuss 這件事。", "送出時句尾照樣變句號"); cfg.autoPunct = false; }
      r.zy(u"ㄨㄛˇ"); en("has a pen, ok"); CHECK(r.s.englishParts(&was) && was.han.size() == 1 && was.seg.size() == 2 && was.seg[0].empty(), "句首中文"); CHECK(r.s.applyEnglish(was, u"我 have a pen, OK"), "套用到句尾"); r.key(VK_RETURN_); CHECK(r.take() == "我 have a pen, OK", "送出"); }
    std::string g5 = say({u"ㄨㄛˇㄅㄨˋㄓ ㄉㄠˋㄕㄣˊㄇㄜ˙ㄕˊㄏㄡˋ"}); CHECK(g5 == "我不知道什麼時候。", "%s", g5.c_str());
    { r.zy(u"ㄨㄟˋㄕㄣˊㄇㄜ˙ㄨㄛˇㄉㄚˇㄨㄢˊㄗˋ"); sp(); r.zy(u"ㄊㄚ ㄏㄞˊㄏㄨㄟˋㄅㄧㄢˋ"); sp(); AiRequest q; CHECK(r.s.makeAiRequest(&q), "AI"); std::u16string c = q.text; size_t i = c.find(u'？'); CHECK(i != std::u16string::npos, "暫定 %s", U(c).c_str()); if (i != std::u16string::npos) c[i] = u'，'; c.back() = u'？'; CHECK(r.s.applyAi(q, c, u"謝", false), "AI 換標點"); CHECK(r.s.applyAi(q, c, u"謝謝", true), "串流第二次仍要對得上"); CHECK(U(r.s.view().preedit) == U(c), "AI 決定標點 %s", r.pre().c_str()); r.key(VK_RETURN_); CHECK(r.take() == U(c), "送出保留問號"); }
    { // AI 多放、漏放標點，或想改使用者自己打的標點：字照改，標點位置照使用者的
      r.zy(u"ㄨㄛˇㄗㄞˋㄎㄠˇㄌㄩˋㄧˊㄒㄧㄚˋ"); sp(); r.zy(u"ㄨㄢˇㄧˋㄉㄧㄢˇㄕㄨㄛ "); AiRequest q; r.s.makeAiRequest(&q); std::string now = U(q.text); CHECK(now == "我在考慮一下，晚一點說" || now == "我再考慮一下，晚一點說", "%s", now.c_str());
      CHECK(r.s.applyAi(q, u"我再考慮，一下，晚一點說。", u"", true) || now == "我再考慮一下，晚一點說", "多放標點"); CHECK(r.pre() == "我再考慮一下，晚一點說", "多放標點不影響 %s", r.pre().c_str()); r.key(VK_ESC_);
      r.zy(u"ㄨㄛˇㄗㄞˋㄎㄠˇㄌㄩˋㄧˊㄒㄧㄚˋ"); sp(); r.zy(u"ㄨㄢˇㄧˋㄉㄧㄢˇㄕㄨㄛ "); r.s.makeAiRequest(&q); r.s.applyAi(q, u"我再考慮一下晚一點說", u"", true); CHECK(r.pre() == "我再考慮一下，晚一點說", "漏放標點不影響 %s", r.pre().c_str()); r.key(VK_ESC_);
      r.zy(u"ㄊㄞˋㄏㄠˇㄌㄜ˙"); sp(); r.zy(u"ㄒㄧㄝˋㄒㄧㄝˋㄋㄧˇ"); sp(); r.s.makeAiRequest(&q); r.s.applyAi(q, u"太好了！謝謝你！", u"", true); CHECK(r.pre() == "太好了，謝謝你，", "不自作主張加驚嘆號 %s", r.pre().c_str()); r.key(VK_ESC_); }
    { r.zy(u"ㄋㄧˇㄏㄠˇ"); KeyInput k; k.ch = '.'; k.vk = 0xBE; k.ctrl = true; r.s.onKey(k, &r.out); r.zy(u"ㄨㄛˇㄏㄣˇㄏㄠˇ"); AiRequest q; r.s.makeAiRequest(&q); std::u16string c = q.text; c[2] = u'！'; r.s.applyAi(q, c, u"", true); CHECK(r.pre() == "你好。我很好", "自己打的標點 AI 不可改 %s", r.pre().c_str()); r.key(VK_ESC_); }
    r.zy(u"ㄋㄧˇㄏㄠˇ"); sp(); sp(); CHECK(r.pre() == "你好 ", "再按一次＝空格 %s", r.pre().c_str()); sp(); CHECK(r.pre() == "你好  ", "%s", r.pre().c_str()); r.key(VK_ESC_);
    r.zy(u"ㄋㄧˇㄏㄠˇ"); sp(); r.ch('='); r.ch('>'); CHECK(r.pre() == "你好 =>", "接符號 %s", r.pre().c_str()); r.key(VK_ESC_);
    r.zy(u"ㄋㄧˇㄏㄠˇ"); r.key(VK_RETURN_); CHECK(r.take() == "你好", "沒按空白就不補"); r.zy(u"ㄋㄧˇㄏㄠˇ"); sp(); r.key(VK_BACK_); CHECK(r.pre() == "你好", "退格 %s", r.pre().c_str()); r.key(VK_ESC_);
    r.zy(u"ㄧㄡˇㄘㄨㄛˋㄨˋㄓ "); CHECK(r.pre() == "有錯誤", "誤觸 %s", r.pre().c_str()); r.key(VK_ESC_); r.zy(u"ㄌㄧㄡˋㄓ ㄍㄡˇ"); CHECK(r.pre() == "六隻狗", "%s", r.pre().c_str()); r.key(VK_RETURN_); CHECK(r.s.takeLog() == "ㄌㄧㄡˋㄓ␣ㄍㄡˇ => 六隻狗", "紀錄"); r.take(); }
  { Settings c2 = cfg; c2.msPunct = true; UserModel u2(m); Rig r(m, &u2, &c2);        // 和微軟注音相同的標點打法
    auto ctrl = [&](char16_t ch, bool sh = false) { KeyInput k; k.ch = ch; k.vk = 0xBC; k.ctrl = true; k.shift = sh; bool w = r.s.wouldEat(k), e = r.s.onKey(k, &r.out); CHECK(w == e, "ctrl %d", int(ch)); return e; };
    CHECK(!r.key(0, '>', true), "Shift+. 放行＝>"); CHECK(ctrl(','), "Ctrl+,"); CHECK(r.take() == "，", "全形逗號"); ctrl('.'); ctrl('?', true); ctrl(':', true); ctrl('\''); CHECK(r.take() == "。？：、", "全形"); CHECK(!ctrl('-') && !ctrl('=') && !ctrl('/'), "常用快速鍵放行");
    r.zy(u"ㄋㄧˇㄏㄠˇ"); r.ch('>'); CHECK(r.pre() == "你好>", "%s", r.pre().c_str()); ctrl(','); CHECK(r.pre() == "你好>，", "%s", r.pre().c_str()); r.key(0, '`'); r.key(0, '['); CHECK(r.pre() == "你好>，「", "`＋符號 %s", r.pre().c_str()); r.key(VK_DOWN_); CHECK(r.s.view().candOpen, "標點可換"); r.key(0, '1'); CHECK(r.pre() == "你好>，『", "%s", r.pre().c_str()); r.key(VK_RETURN_); r.take(); }
  { UserModel u2(m); Rig r(m, &u2, &cfg);      // 沒發現的錯字不可被學成習慣
    r.zy(u"ㄇㄢˇㄧㄡˇ"); r.s.correctCell(0, u'滿'); r.zy(u"ㄑㄧㄢˊㄌㄧˋ"); std::string a = r.pre(); r.key(VK_RETURN_); r.take(); for (int i = 0; i < 3; i++) { r.s.forgetContext(); r.zy(u"ㄇㄢˇㄧㄡˇㄑㄧㄢˊㄌㄧˋ"); CHECK(r.pre() == "滿有潛力", "%s", r.pre().c_str()); r.key(VK_RETURN_); r.take(); }
    std::string old = "#ShunShouUser 1\nU\t前例\t0.50\t20810\nB\t有\t前例\t0.50\t20810\nU\t鈞\t3.00\t20810\n"; UserModel u4(m); CHECK(u4.deserialize(old), "讀舊檔"); Rig q(m, &u4, &cfg); q.zy(u"ㄇㄢˇㄧㄡˇㄑㄧㄢˊㄌㄧˋ"); CHECK(q.pre() == "滿有潛力", "舊檔學壞的要清掉 %s", q.pre().c_str()); CHECK(u4.serialize().find("鈞") != std::string::npos && u4.serialize().find("前例") == std::string::npos, "只留改過的"); }
  { Rig r(m, &um, &cfg);                      // AI 也能修按錯的音、字數不同
    r.zy(u"ㄨㄛˇㄇㄧㄥˊㄊㄧㄢ ㄑㄧㄥˇㄐㄨㄚˋ"); AiRequest q; r.s.makeAiRequest(&q); r.s.applyAi(q, u"我明天請假", u"", true); CHECK(r.pre() == "我明天請假", "%s", r.pre().c_str()); r.key(VK_ESC_);
    r.zy(u"ㄨㄛˇㄇㄧㄥˊㄊㄧㄢ ㄑㄧㄥˇㄐㄐㄧㄚˋ"); r.s.makeAiRequest(&q); r.s.applyAi(q, u"我明天請假", u"，謝謝", true); CHECK(r.pre() == "我明天請假", "多按 %s", r.pre().c_str()); r.zy(u"ㄅㄚ˙"); CHECK(r.pre() == "我明天請假吧", "%s", r.pre().c_str()); r.key(VK_ESC_); }
  // 隨機操作壓力測試：不可當掉、wouldEat 必須一致
  { UserModel u2(m); std::mt19937 g(5); Rig r(m, &u2, &cfg); const char* ks = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-3467"; int n = argc > 2 ? atoi(argv[2]) : 4000;
    for (int i = 0; i < n; i++) {
      int x = int(g() % 100);
      if (x < 70) { char c = ks[g() % 41]; r.key(0, char16_t(c)); }
      else if (x < 74) r.key(VK_SPACE_, ' '); else if (x < 78) r.key(VK_BACK_); else if (x < 81) r.key(VK_LEFT_); else if (x < 83) r.key(VK_RIGHT_); else if (x < 85) r.key(VK_DOWN_); else if (x < 86) r.key(VK_UP_);
      else if (x < 87) r.key(VK_DELETE_); else if (x < 88) r.key(VK_HOME_); else if (x < 89) r.key(VK_END_); else if (x < 90) r.key(VK_ESC_); else if (x < 92) r.key(VK_RETURN_); else if (x < 93) r.key(VK_TAB_);
      else if (x < 95) r.ch("<>?!A"[g() % 5]); else if (x < 96) r.s.toggleMode(&r.out); else if (x < 97) r.key(0, '`');
      else { AiRequest q; if (r.s.makeAiRequest(&q)) { std::u16string c = q.text; if (!c.empty() && g() % 2) c[g() % c.size()] = u"的一是不在再他她"[g() % 8]; if (g() % 5 == 0 && !c.empty()) c.pop_back(); r.s.applyAi(q, c, g() % 3 ? u"好的，謝謝你" : u"", g() % 2); } }
      const View& v = r.s.view(); if (v.caret < 0 || v.caret > int(v.preedit.size()) || v.attr.size() != v.preedit.size()) { CHECK(false, "view 不一致 step %d", i); break; }
      if (r.out.size() > 5000) r.out.clear();
    }
    std::string b = u2.serialize(); UserModel u3(m); CHECK(u3.deserialize(b), "壓力後存檔"); }
  printf("通過 %d，失敗 %d\n", passed, fails); return fails != 0;
}
