#pragma once
// 組字狀態機：處理按鍵、游標、選字、灰字、AI 結果。與平台無關
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "decoder.h"

namespace ss {

struct Settings {
  Layout layout = LAYOUT_DACHEN;
  int perPage = 9; bool candFull = false;      // 每欄幾個字；選字時直接打開全頁
  bool ghostLocal = false;       // 本機灰字
  bool learn = true;
  bool jumpEnd = true;           // 選字後游標回句尾
  bool fuzzyTone = true, fuzzyEn = true, fuzzyZh = false;
  bool hintBar = true;           // 簡拼時自動列出其他候選
  bool fixTypos = true;          // 按錯鍵時依整句自動修正
  bool aiCorrect = true;         // 套用 AI 校正
  bool aiGhost = false;          // 顯示 AI 續寫
  bool afterCommit = false;      // 送出後繼續預測下一句
  bool autoPunct = true;         // 一句打完按空白：自動補標點
  bool msPunct = true;           // 標點打法和微軟注音相同：Shift＝半形、Ctrl＝全形；false＝Shift 直接出全形
  int maxLen = 48;               // 組字上限（字）
  std::vector<std::pair<std::u16string, std::u16string>> phrases;      // 固定常用語：打出代號後按 Tab，換成整串內容
};

// 與 Windows VK 相同的數值
enum { VK_BACK_ = 0x08, VK_TAB_ = 0x09, VK_RETURN_ = 0x0D, VK_ESC_ = 0x1B, VK_SPACE_ = 0x20, VK_PRIOR_ = 0x21, VK_NEXT_ = 0x22,
       VK_END_ = 0x23, VK_HOME_ = 0x24, VK_LEFT_ = 0x25, VK_UP_ = 0x26, VK_RIGHT_ = 0x27, VK_DOWN_ = 0x28, VK_DELETE_ = 0x2E };

struct KeyInput {
  int vk = 0;
  char16_t ch = 0;               // 美式配置下（含 Shift）產生的字元，沒有則 0
  bool shift = false, ctrl = false, alt = false, caps = false, numpad = false;
};

enum GhostSrc : uint8_t { GHOST_NONE = 0, GHOST_LOCAL = 1, GHOST_HISTORY = 2, GHOST_AI = 3, GHOST_PHRASE = 4 };
enum Attr : uint8_t { AT_TEXT = 0, AT_RAW = 1, AT_AI = 2, AT_FOCUS = 3 };

struct View {
  std::u16string preedit; int caret = 0; std::vector<uint8_t> attr;
  bool candOpen = false; std::vector<std::u16string> cands; int candSel = 0, candPage = 0, candPages = 0, candRows = 0, candTotal = 0;      // candRows>0＝全頁（一欄 candRows 個，由上而下、再往右）
  int symCat = -1, symSel = 0;   // 全頁符號表：目前分類（-1＝沒開）、選到第幾個
  std::vector<std::u16string> hints;
  std::u16string ghost; uint8_t ghostSrc = GHOST_NONE;
  bool chinese = true;
  int candCaret = 0;             // 候選窗應對齊的組字位置
};

struct AiRequest {
  uint64_t rev = 0;
  std::vector<Key> keys;
  struct Cell { int s, e; char16_t c; bool lit, abbr, raw; std::u16string zy; bool aut = false; };
  std::vector<Cell> cells;
  std::u16string before, text;
  bool afterCommit = false;
};

class Session {
 public:
  Session(const Model& m, UserModel* u, const Settings* cfg);

  bool wouldEat(const KeyInput& k) const;
  bool onKey(const KeyInput& k, std::u16string* commit);      // 回傳是否吃掉
  void toggleMode(std::u16string* commit);
  void setChinese(bool on) { chinese_ = on; refreshView(); }
  bool chinese() const { return chinese_; }
  void flush(std::u16string* commit);                         // 強制送出（失去焦點、切換）
  void reset();                                               // 丟棄組字
  void setBefore(const std::u16string& text);                 // 游標前文字（由應用程式取得）
  void forgetContext();
  bool selectCandidate(int indexInPage, std::u16string* commit, bool keep = false);      // 滑鼠點選；keep＝選完不關（符號表）
  void symbolCategory(int c); void expandCandidates(bool on); void closePanel();
  const View& view() const { return view_; }
  bool composing() const { return !keys_.empty(); }
  uint64_t rev() const { return rev_; }
  const std::u16string& before() const { return before_; }

  bool makeAiRequest(AiRequest* r) const;
  // 套用 AI 結果；done=false 表示串流中途。回傳畫面是否改變
  bool applyAi(const AiRequest& r, const std::u16string& corrected, const std::u16string& next, bool done);
  bool doubtful() const { return !keys_.empty() && (fixes() > 0 || dec_.margin() < 2.5f); }   // 本機沒把握，值得請 AI 看一下
  // AI 看過目前的內容、或使用者正照著 AI 的預測打：不必再問
  bool planAlive() const { return ghostSrc_ == GHOST_AI && ghost_.size() >= 2 && (planUsed_ > plan_.base || keys_.size() <= plan_.keys.size()); }
  bool atBreak() const { return !keys_.empty() && cur_ == int(keys_.size()) && keys_.back().t == K_LIT; }      // 剛打完一小句（最後是標點或空格）
  bool midSyllable() const { return typing_ && pendingAt(cur_); }
  void dropGhost();
  std::string takeLog() { std::string s; s.swap(log_); return s; }      // 最近一次送出的「實際按鍵 → 結果」，供使用者回報
  bool settle();                 // 停頓一下時呼叫：最後一個音節也視為打完，再檢查一次整句。回傳畫面是否改變
  bool canSettle() const { return !settled_ && typing_ && !keys_.empty() && cfg_->fixTypos && !noFix_; }
  bool undoFix();                // 還原自動修正（這次組字不再修）
  const std::vector<Key>& keys() const { return keys_; }
  bool correctCell(int cell, char16_t c);      // 把第 cell 個字改成 c（等同使用者親自選字；測試用）
  int cellCount() const { return int(cells_.size()); }
  int fixes() const { int n = 0; for (auto& c : cells_) n += c.fixed; return n; }
  void refresh() { update(); }
  std::u16string fullText() const;                            // 整句轉換結果（含未完成音節）
  // 組字中夾的英文：先記下當時的樣子；fixed 是整句改好的樣子，中文不可改，只換英文的部分
  struct EnParts { std::u16string han; std::vector<std::u16string> seg; };
  bool englishParts(EnParts* o) const { return englishParts(o, nullptr, true); }
  bool applyEnglish(const EnParts& was, const std::u16string& fixed);

 private:
  struct Cell { int s, e; std::u16string t; int word; bool raw; bool fixed = false; };
  struct Plan { std::u16string text; std::vector<uint8_t> changed; std::vector<std::pair<int, int>> span; std::vector<Key> keys; size_t base = 0; bool on = false; bool ghost = true; };
  void update();
  void refreshView();
  void buildCells();
  bool englishParts(EnParts* o, std::vector<std::pair<int, int>>* at, bool marks) const;
  bool pendingAt(int k) const;                 // 鍵位置 k 前是否為未完成音節
  int cellEndingAt(int k) const;
  int cellStartingAt(int k) const;
  void insertKey(Key k);
  void eraseKeys(int a, int b);
  void openCandidates(int cell);
  void openSymbols();
  void symbolMove(int vk); void symbolPick(int i, std::u16string* commit, bool keep);
  int per() const { return cfg_->perPage < 1 ? 1 : cfg_->perPage > 9 ? 9 : cfg_->perPage; }
  int pageSize() const { return per() * (candAll_ ? 10 : 1); }
  void closeCandidates();
  void loadCandidates();
  void pick(int idx);
  std::u16string takeAll(bool withGhost);
  void learnPath(const std::vector<Word>& path);
  std::vector<Pin> planPins(size_t* used, bool* full) const;
  bool historyGhost();                         // 常打的句子（含地址）
  void localGhost();                           // 本機模型的續寫
  void computePhrase();                        // 句尾是不是固定常用語的代號
  std::vector<Pin> addressPins() const;        // 路名後面的「數字＋段巷弄號樓」
  bool sounds(int s, int e, char16_t c) const; // 這幾個鍵可不可以唸成 c（沒打聲調就不看聲調）
  void computeHints();
  Key autoMark();                              // 依目前這一小句決定補「，」或「？」
  std::u16string punct(char16_t c) const;
  static std::u16string fullPunct(char16_t c);
  static bool ctrlPunct(char16_t c);
  LmState leftStateOf(int key) const;
  void trimLong(std::u16string* commit);
  int suspicious() const;
  std::u16string sentencePrefix() const;

  const Model& m_; UserModel* u_; const Settings* cfg_;
  Decoder dec_, fix_;                          // 一般解碼；考慮按錯鍵的解碼
  bool noFix_ = false, settled_ = false;
  std::vector<Key> enKeys_; std::vector<Pin> enPins_; uint64_t enRev_ = 0;      // 採用英文修正之前的樣子（Ctrl+Z）
  bool isTypo(int s, int e, char16_t c) const { return !Decoder::regular(keys_, s, e) || dec_.matchCost(keys_, s, e, c, true) >= 99.f; }
  int openRun() const;                         // 還在輸入的音節起點；沒有則為鍵數
  void tally(int* toned, int* loose, bool open) const;   // 有打聲調、沒打聲調的音節數
  bool chinese_ = true;
  std::vector<Key> keys_;
  int cur_ = 0;
  bool typing_ = false;                        // 剛輸入注音符號，尾端音節以注音顯示
  std::vector<Pin> user_;                      // 使用者親自選的字
  std::vector<Word> path_;
  std::vector<Cell> cells_;
  std::u16string before_; LmState ctx_;
  Plan plan_; size_t planUsed_ = 0;
  std::u16string ghost_, idleGhost_; uint8_t ghostSrc_ = 0;
  std::vector<std::u16string> hints_;
  std::u16string phrase_; size_t phraseLen_ = 0;   // 目前句尾代號對應的內容、代號字數
  // 選字
  bool candOpen_ = false, symMode_ = false, fromEnd_ = false, candAll_ = false; int focus_ = 0, sel_ = 0, symCat_ = 0;
  std::vector<Candidate> cand_;
  int loose_ = 0;                              // 目前組字中省略聲調的音節數
  float style_ = 1.f;                          // 1=都打聲調 0=都省略
  uint64_t rev_ = 1; std::string log_;
  View view_;
};
}  // namespace ss
