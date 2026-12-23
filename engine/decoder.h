#pragma once
// 解碼器：把注音鍵序列（可省略聲調、可只打聲母）轉成最可能的文字
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "model.h"
#include "usermodel.h"

namespace ss {

// 各種代價（自然對數單位），由 tools/bench 在驗證集上調整
struct Tuning {
  float c_abbr_syllabic = 1.6f;   // ㄓㄔㄕㄖㄗㄘㄙ 只打聲母、當成別的音節
  float c_abbr_med = 3.2f;        // 打了聲母+介音，但當成更長的音節
  float c_abbr_med_free = 0.2f;
  float c_skip_med = 4.5f;        // 省略介音而保留韻母
  float c_skip_med_free = 1.5f;
  float c_toned_abbr = 3.0f;      // 已打聲調卻是不完整音節（且完整音節存在）
  float c_split = 2.3f;           // 本可合成一個音節卻拆開
  float c_split_toned = 5.0f;
  float c_fz_neutral = 3.0f;      // 輕聲 / 本調
  float c_fz_tone = 6.5f;
  float c_fz_en = 6.0f;
  float c_fz_zh = 5.0f;
  float c_raw = 22.f;
  // 按錯鍵（每個音節最多一處）
  float t_sub = 7.0f;             // 按到隔壁鍵
  float t_sound = 6.0f;           // 音近混淆：ㄓㄗ ㄔㄘ ㄕㄙ ㄖㄌ ㄋㄌ ㄢㄤ
  float t_trans = 6.0f;           // 前後兩鍵顛倒
  float t_perm = 9.0f;            // 整個順序打亂
  float t_omit = 7.0f;            // 漏按
  float t_dup = 5.5f;             // 同一鍵按了兩下
  float t_ins = 6.5f;             // 多碰到隔壁鍵
  float t_far = 10.0f;            // 多了不相干的鍵
  float t_over = 4.5f;            // 先按錯、接著按對的（同一類符號後者取代前者）
  float t_stray = 4.5f;           // 按聲調時碰到旁邊的鍵，又按了空白
  float pair = 0.3f;              // 遠距離搭配的份量
  float t_valid = 0.5f;           // 原本打的就是合法音節：更保守
  float t_single = 0.0f;          // 用在單字詞：更保守
  float t_untoned = 2.0f;         // 沒打聲調的區間線索較少：更保守
  float t_uni = -8.5f;            // 單字詞至少要這麼常用
};
Tuning& tune();

struct Pin { int s = 0, e = 0; char16_t c = 0; bool hard = false; float w = 4.f; };   // 鍵區間 [s,e) 指定輸出 c

struct Word {
  int id = -1;                 // 基本詞 / 自造詞編號；-1=字面字元，-2=無法轉換的注音
  std::u16string text;
  int s = 0, e = 0;            // 鍵區間
  std::vector<int> ends;       // 每個字對應的鍵結束位置
  bool han() const { return id >= 0; }
};

struct DecodeOptions {
  float spaceTone = 5.f;       // 空白鍵結尾但不是一聲的代價
  bool fuzzyTone = true;       // 聲調打錯容錯
  bool fuzzyEn = true;         // ㄣㄥ 不分容錯
  bool fuzzyZh = false;        // ㄓㄗ ㄔㄘ ㄕㄙ 不分
  int beam = 28;
  bool typo = false;           // 考慮按錯鍵
  Layout layout = LAYOUT_DACHEN;
  int typoEnd = 1 << 30;       // 只修正到這個鍵位置之前（後面還在輸入）
  float noTone = 0;            // 平常都打聲調的人，沒打聲調就換下一個音節比較可疑
  std::vector<int> keep;       // 這些鍵位置起頭的音節不可當成按錯（例如數字）
  float order = 5.5f;          // 同一音節的符號不照「聲母→介音→韻母」順序打的代價（都打聲調的人幾乎不扣）
  bool operator==(const DecodeOptions& o) const {
    return spaceTone == o.spaceTone && fuzzyTone == o.fuzzyTone && fuzzyEn == o.fuzzyEn && fuzzyZh == o.fuzzyZh && beam == o.beam && typo == o.typo && layout == o.layout && noTone == o.noTone && order == o.order && keep == o.keep;
  }
};

struct Candidate {
  std::u16string text;
  int s = 0, e = 0;
  std::vector<int> ends;
  std::vector<uint16_t> syl;
  float score = 0;
  float cost = 0;              // 打法與讀音的符合程度（0＝完全符合）
  int id = -1;
};

class Decoder {
 public:
  Decoder(const Model& m, UserModel* u);

  // 解碼；與上次相同的前綴會沿用
  void decode(const std::vector<Key>& keys, const std::vector<Pin>& pins, const LmState& ctx, const DecodeOptions& opt);
  void release();                           // 組字結束後釋放中間結果
  std::vector<Word> best() const;
  std::vector<std::vector<Word>> nbest(int k) const;
  float bestScore() const;
  LmState endState() const;                 // 最佳路徑結尾的語言模型狀態

  // 從鍵位置 s 開始、所有可能的詞與字（不受路徑影響），以前後文評分
  std::vector<Candidate> candidates(int s, int mustEnd, const LmState& left, const std::vector<Word>& right) const;

  // 灰字：依最佳路徑預測後續。minP=第一步門檻
  std::u16string predict(const std::vector<Word>& path, const LmState& ctx, float minP, int maxChars, float* conf) const;

  // 字 c 是否可能由鍵 [s,e) 打出；回傳代價，不行則 >= 99
  float matchCost(const std::vector<Key>& keys, int s, int e, char16_t c, bool allowFuzzy) const;
  // 找出字 c 在該鍵區間最合理的音節
  int matchSyl(const std::vector<Key>& keys, int s, int e, char16_t c) const;

  float lmScore(const LmState& st, int w, LmState* ns) const;       // 含使用者偏好
  LmState advance(const LmState& st, const std::u16string& text) const;   // 以文字推進狀態（送出後的前文）
  LmState contextState(const std::u16string& before) const;         // 由游標前文字建立狀態
  std::vector<int> segment(const std::u16string& han) const;        // 純文字斷詞
  const Model& model() const { return m_; }
  std::u16string wordText(int id) const;
  bool blocked(const std::u16string& w) const;                      // 不主動預測的詞（粗口等）
  int litWord(char16_t c) const;
  std::vector<int> unitEnds(const std::vector<Key>& keys, int i) const;   // 從鍵 i 起一個音節可能的結尾（長→短）
  // 按錯鍵：字 c 由鍵 [s,e) 打出（恰好錯一處）的代價；不行則 >= 99
  float typoCost(const std::vector<Key>& keys, int s, int e, char16_t c, Layout lay, int* syl = nullptr) const;
  bool typoSpan(const std::vector<Key>& keys, int s, int e) const;        // 該區間是否可以當成一個（打錯的）音節
  static bool regular(const std::vector<Key>& keys, int s, int e);        // 是否為一個音節（每類符號至多一個，順序不拘；聲調在最後）
  static bool ordered(const std::vector<Key>& keys, int s, int e);        // 是否照 聲母→介音→韻母 的順序
  // 把一整句文字對齊到按鍵（容許按錯鍵）；成功時填入每個字的鍵區間，typos＝用到幾處按錯
  bool align(const std::vector<Key>& keys, const std::u16string& text, Layout lay, std::vector<std::pair<int, int>>* span, int* typos) const;
  // 依同一句中較遠的詞重新挑同音詞（例：按到…按鍵／案件）；before＝前文最後幾個詞，skip(i)＝第 i 個詞不可動
  template <class F> void rerank(std::vector<Word>& path, const LmState& ctx, const std::vector<int>& before, F skip) const {
    if (!m_.hasPairs()) return;
    int nc = 0; for (int b : before) nc += m_.pairWord(b); for (auto& w : path) nc += w.id >= 0 && m_.pairWord(w.id);
    if (nc < 2) return;
    const int B = int(before.size()); LmState st = ctx;
    for (size_t i = 0; i < path.size(); i++) {
      if (path[i].han() && path[i].id < m_.nWords() && !skip(i)) {
        std::vector<int> cx; for (int j = int(i) - 10; j <= int(i) + 10 && j < int(path.size()); j++) { if (j >= int(i) - 1 && j <= int(i) + 1) continue; int x = j >= 0 ? path[size_t(j)].id : B + j >= 0 ? before[size_t(B + j)] : -1; if (m_.pairWord(x)) cx.push_back(x); }
        if (!cx.empty()) rerankOne(path, i, st, cx);
      }
      LmState ns; int id = path[i].id >= 0 ? path[i].id : path[i].id == -1 && !path[i].text.empty() ? litWord(path[i].text[0]) : int(W_UNK);
      if (id < m_.nWords()) { if (!((id == W_ENG || id == W_NUM) && st.w1 == id)) { m_.score(st, id, &ns); st = ns; } } else { st.w1 = id; st.bi = -1; }
    }
  }
  float margin() const;                                                   // 最佳與次佳整句的分數差（越小越沒把握）
  std::vector<int> charsOf(int syl) const;                                // 該音節的單字（依常用程度）

 private:
  struct Pat {                         // 一種（可能不完整的）音節打法
    std::vector<float> cost;           // 每個音節的代價，INF=不符
    std::vector<uint8_t> fuzzy;
    std::vector<std::pair<int, float>> roots;     // 第一層節點（含模糊）
    std::vector<std::pair<int, float>> chars;     // 單字候選（詞編號, 代價），依機率排序
  };
  struct Hyp { float s; int prev; int word; int bi; int from; uint8_t nu; uint8_t ends[12]; };
  void rerankOne(std::vector<Word>& path, size_t i, const LmState& st, const std::vector<int>& cx) const;
  struct Unit { int e; const Pat* p; float cost; bool typo; };
  struct Edge { int word; float cost; uint8_t nu; uint8_t ends[12]; };

  const Pat& pattern(int i, int m, int f, int tone, int spaceB) const;
  const Pat& typoPattern(const Key* k, int n, Layout lay) const;
  void units(const std::vector<Key>& k, int i, std::vector<Unit>& out) const;
  void expand(int i, int minEnd);
  template <class F> void walk(const std::vector<Key>& keys, int start, F emit) const;
  void finalize(int j);
  bool pinOk(int s, const uint8_t* ends, int nu, const char16_t* txt, float* bonus) const;
  std::vector<Word> trace(int node, int idx) const;
  int spaceBucket() const;

  const Model& m_;
  UserModel* u_;
  struct Shared { std::unordered_map<int, Pat> pats; std::unordered_map<uint64_t, Pat> tpats; std::vector<uint8_t> canon; std::vector<std::vector<Edge>> eg; };   // 同一模型的所有解碼器共用（呼叫端需自行上鎖）
  std::shared_ptr<Shared> sh_;
  std::vector<uint8_t> exists_;        // [i][m][f] 是否有音節
  std::vector<Key> keys_;
  std::vector<Pin> pins_;
  std::vector<int> pinAt_;             // 鍵位置 → pin 索引（起點）或 -1
  std::vector<uint8_t> pinIn_;         // 位置在 pin 內部（不可作為邊界）
  LmState ctx_;
  DecodeOptions opt_;
  uint32_t uver_ = 0;
  std::vector<std::vector<Hyp>> beam_;
  std::vector<uint8_t> done_;
  std::unordered_map<std::u16string, int> blocked_;
};
}  // namespace ss
