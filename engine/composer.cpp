#include "composer.h"
#include "symbols.h"
#include "mark.h"
#include <algorithm>
#include <cmath>

namespace ss {
static bool numeral(char16_t c) { static const std::u16string N = u"零一二兩三四五六七八九十百千萬億"; return N.find(c) != std::u16string::npos; }
static bool sentenceEnd(char16_t c) { return c == u'。' || c == u'？' || c == u'！' || c == '\n' || c == '\r'; }
static bool boundary(char16_t c) { return sentenceEnd(c) || c == u'，' || c == ' ' || c == u'；' || c == u'：' || c == u'、' || c == u'…' || c == '\t'; }
// 這次組字之前已經在畫面上的文字：半形標點、括號、表格分隔也算新的一句（「地址:」後面接著打地址）；10:30、1,000 不算
static bool boundaryAt(const std::u16string& t, size_t i) {
  static const std::u16string S = u",:;?!()[]{}<>|\"（）「」『』【】《》〈〉｜";
  const char16_t c = t[i]; if (boundary(c)) return true;
  if (S.find(c) == std::u16string::npos) return false;
  auto dig = [&](size_t k) { return k < t.size() && t[k] >= '0' && t[k] <= '9'; };
  return !((c == ',' || c == ':') && i > 0 && dig(i - 1) && dig(i + 1));
}

Session::Session(const Model& m, UserModel* u, const Settings* cfg) : m_(m), u_(u), cfg_(cfg), dec_(m, u), fix_(m, u) { refreshView(); }

// 同類符號，按 ↓ 可以換
static const char16_t* VARIANTS[] = {u"，,、；", u"。.．·…", u"？?", u"！!", u"：:", u"；;，", u"、\\＼，", u"「『【〔（《〈“‘[({", u"」』】〕）》〉”’])}", u">＞→》〉≧", u"<＜←《〈≦", u"=＝≠≒≡", u"-－—–＿～", u"_＿—", u"~～", u"+＋±", u"*＊×※★", u"/／÷", u"%％℃", u"&＆", u"#＃", u"@＠", u"$＄€¥£", u"^︿↑", u"|｜", u"\"＂“”", u"'’‘", u"…⋯—"};
static const char16_t* variantsOf(char16_t c) { for (auto* v : VARIANTS) for (const char16_t* p = v; *p; p++) if (*p == c) return v; return nullptr; }

std::u16string Session::fullPunct(char16_t c) {      // Ctrl＋符號、`＋符號：對應的全形符號
  switch (c) {
    case ',': return u"，"; case '.': return u"。"; case '\'': return u"、"; case '\\': return u"、";
    case '[': return u"「"; case ']': return u"」"; case '{': return u"『"; case '}': return u"』";
  }
  return c > 0x20 && c < 0x7F ? std::u16string(1, char16_t(c + 0xFEE0)) : std::u16string(1, c);
}
bool Session::ctrlPunct(char16_t c) { static const std::u16string S = u",.;'[]:?!\"{}()<>"; return c && S.find(c) != std::u16string::npos; }    // 不含 - = / 等常用快速鍵

std::u16string Session::punct(char16_t c) const {
  if (cfg_->msPunct) return std::u16string(1, c);     // 和微軟注音相同：直接打＝半形
  switch (c) {
    case ',': case '<': return u"，";
    case '.': case '>': return u"。";
    case '?': return u"？";
    case '!': return u"！";
    case ':': return u"：";
    case '"': return u"；";
    case ';': return u"；";
    case '\'': case '\\': return u"、";
    case '[': return u"「"; case ']': return u"」";
    case '{': return u"『"; case '}': return u"』";
    case '(': return u"（"; case ')': return u"）";
    case '~': return u"～";
    default: return std::u16string(1, c);
  }
}

bool Session::pendingAt(int k) const { return k > 0 && k <= int(keys_.size()) && keys_[size_t(k - 1)].sym(); }
int Session::cellEndingAt(int k) const { for (size_t i = 0; i < cells_.size(); i++) if (cells_[i].e == k) return int(i); return -1; }
int Session::cellStartingAt(int k) const { for (size_t i = 0; i < cells_.size(); i++) if (cells_[i].s == k) return int(i); return -1; }

static bool symbolKey(const KeyInput& k) { return k.ctrl && k.alt && !k.shift && k.vk == 0xBC; }      // Ctrl+Alt+逗號：全頁符號表（和微軟注音相同）

bool Session::wouldEat(const KeyInput& k) const {
  const bool comp = !keys_.empty();
  if (symbolKey(k)) return true;
  if (k.alt) return false;
  if (k.ctrl) return (comp && k.vk == 'Z' && !k.shift) || ((comp || chinese_) && ctrlPunct(k.ch));
  if (comp || candOpen_) {
    switch (k.vk) {
      case VK_BACK_: case VK_TAB_: case VK_RETURN_: case VK_ESC_: case VK_SPACE_: case VK_PRIOR_: case VK_NEXT_: case VK_END_: case VK_HOME_:
      case VK_LEFT_: case VK_UP_: case VK_RIGHT_: case VK_DOWN_: case VK_DELETE_: return true;
    }
    return k.ch >= 0x20 && k.ch < 0x7F;
  }
  if (!chinese_ || k.caps) return false;
  if (k.vk == VK_TAB_) return !view_.ghost.empty() && !k.shift;
  if (k.numpad || k.ch <= 0x20 || k.ch >= 0x7F) return false;
  if (k.shift && ((k.ch >= 'A' && k.ch <= 'Z') || (k.ch >= 'a' && k.ch <= 'z'))) return false;
  Key q;
  if (!k.shift && layoutKey(cfg_->layout, char(k.ch), &q)) return true;
  if (k.ch == '`') return true;
  return punct(k.ch)[0] != k.ch;          // 會轉成全形標點的才處理
}

Key Session::autoMark() {
  std::u16string t = fullText(); size_t p = t.size(); while (p > 0 && !boundary(t[p - 1])) p--;
  const std::u16string cur = t.substr(p);
  // 看到這一小句之後，回頭確認前一個自動補的標點（「會不會是我不小心，按到其他的按鍵？」）；AI 決定過的不動
  Key r; r.t = K_LIT; r.ch = isAsk(cur) ? u'？' : u'，'; r.aut = 1;
  int prev = -1; for (int i = int(keys_.size()) - 1; i >= 0; i--) if (keys_[size_t(i)].t == K_LIT) { prev = i; break; }
  if (prev >= 0 && keys_[size_t(prev)].aut == 1 && p > 0 && !cur.empty()) {
    size_t q = p - 1; while (q > 0 && !boundary(t[q - 1])) q--;
    Key& k = keys_[size_t(prev)]; const char16_t c = isAsk(t.substr(q, p - 1 - q), cur) ? u'？' : u'，';
    if ((k.ch == u'，' || k.ch == u'？') && k.ch != c) {
      if (c == u'，' && !startsNew(cur)) r.ch = u'？';       // 問句還沒講完：問號移到這一小句後面
      k.ch = c; rev_++;
    }
  }
  return r;
}
// AI 建議的標點要不要採用：只換自動補的；不用驚嘆號（改變語氣）；句尾先不用句號（還會接著打，送出時才換成句號）
static char16_t pickMark(char16_t mine, char16_t ai, bool aut, bool last) {
  if (!aut || mine == ai) return mine;
  if (ai == u'！') ai = mine == u'？' ? u'，' : mine;
  return last && ai == u'。' ? u'，' : ai;
}
// AI 多放、漏放標點時，以使用者的標點位置為準，不因此放棄整句校正
static std::u16string sameMarks(const std::vector<AiRequest::Cell>& cells, const std::u16string& ai) {
  auto mark = [](const AiRequest::Cell& c) { return c.lit && isMark(c.c); };
  std::u16string txt; std::vector<char16_t> at(1, 0); size_t want = 0; for (auto& c : cells) want += !mark(c);
  for (char16_t c : ai) if (isMark(c)) { if (!at.back()) at.back() = c; } else { txt += c; at.push_back(0); }
  if (txt.size() != want) return ai;
  std::u16string o; size_t n = 0; for (auto& c : cells) if (mark(c)) { o += at[n] ? at[n] : c.c; at[n] = 0; } else o += txt[n++];
  return o;
}

void Session::insertKey(Key k) {
  settled_ = false;
  if (k.t == K_LIT && !k.aut && cur_ > 0 && cur_ == int(keys_.size()) && keys_.back().aut) {      // 自動補的標點後面接英數或符號：改回空格；接標點：以新打的為準
    if (k.ch < 0x80) { keys_.back().ch = ' '; keys_.back().aut = 0; } else if (!isHan(k.ch)) eraseKeys(cur_ - 1, cur_); }
  if (cur_ < int(keys_.size())) keys_[size_t(cur_)].brk = true;       // 後面的字不可與新輸入黏成一個音節
  if (!typing_ && cur_ > 0 && k.sym()) k.brk = true;
  for (Pin& p : user_) { if (p.s >= cur_) { p.s++; p.e++; } }
  keys_.insert(keys_.begin() + cur_, k);
  cur_++;
  rev_++;
}

void Session::eraseKeys(int a, int b) {
  settled_ = false;
  const int d = b - a;
  std::vector<Pin> np;
  for (Pin p : user_) { if (p.e <= a) np.push_back(p); else if (p.s >= b) { p.s -= d; p.e -= d; np.push_back(p); } }
  user_.swap(np);
  keys_.erase(keys_.begin() + a, keys_.begin() + b);
  if (cur_ >= b) cur_ -= d; else if (cur_ > a) cur_ = a;
  if (cur_ < int(keys_.size()) && cur_ > 0 && keys_[size_t(cur_)].sym()) keys_[size_t(cur_)].brk = true;
  rev_++;
}

// ---- AI 計畫與目前按鍵的比對 ----
std::vector<Pin> Session::planPins(size_t* used, bool* full) const {
  std::vector<Pin> out; *used = 0; *full = false;
  if (!plan_.on) return out;
  const int n = int(keys_.size());
  int p = 0; size_t i = 0;
  while (i < plan_.text.size() && p < n) {
    char16_t c = plan_.text[i];
    if (keys_[size_t(p)].t == K_LIT) { if (keys_[size_t(p)].ch != c) break; p++; i++; continue; }
    if (i + 1 < plan_.base && i < plan_.span.size()) {          // 已對齊過的字：按鍵沒變就直接沿用
      const std::pair<int, int> z = plan_.span[i]; bool same = z.first == p && z.second <= n && size_t(z.second) <= plan_.keys.size();
      for (int x = z.first; same && x < z.second; x++) { const Key &a = keys_[size_t(x)], &b = plan_.keys[size_t(x)]; same = a.t == b.t && a.v == b.v && a.ch == b.ch; }
      if (!same) break;
      out.push_back({p, z.second, c, false, i < plan_.changed.size() && plan_.changed[i] ? 10.f : 4.f}); p = z.second; i++; continue;
    }
    int best = -1; float bc = i < plan_.base ? 7.2f : 4.0f;
    for (int e : dec_.unitEnds(keys_, p)) {
      float mc = dec_.matchCost(keys_, p, e, c, i < plan_.base);
      // 較短的切法要能讓後面的字接得上才採用；這裡以長切法優先
      if (mc < bc) { bc = mc; best = e; break; }
    }
    if (best < 0) break;
    out.push_back({p, best, c, false, i < plan_.changed.size() && plan_.changed[i] ? 10.f : 4.f});
    p = best; i++;
  }
  *used = i; *full = p >= n;
  return out;
}

void Session::update() {
  if (keys_.empty()) { dec_.release(); fix_.release(); noFix_ = false; path_.clear(); cells_.clear(); ghost_.clear(); phrase_.clear(); hints_.clear(); closeCandidates(); refreshView(); return; }
  // 依打字習慣決定：空白鍵＝一聲 的嚴格程度、注音是否可以不照順序打
  int toned = 0, loose = 0; tally(&toned, &loose, true); loose_ = loose;
  DecodeOptions o; o.fuzzyTone = cfg_->fuzzyTone; o.fuzzyEn = cfg_->fuzzyEn; o.fuzzyZh = cfg_->fuzzyZh;
  o.spaceTone = loose > 0 ? 2.0f : style_ < 0.4f ? 4.0f : 6.5f;
  const bool toneUser = style_ >= 0.7f ? loose <= 1 || toned >= 3 * loose : toned >= 3 && toned >= 4 * loose;      // 每個字都打聲調的人
  if (toneUser) { o.noTone = 5.f; o.order = 0.4f; }
  std::vector<Pin> pins = user_;
  size_t used = 0; bool full = false;
  std::vector<Pin> ai = planPins(&used, &full); planUsed_ = used;
  for (const Pin& a : ai) {
    bool hit = false;
    for (const Pin& q : user_) if (a.s < q.e && q.s < a.e) hit = true;
    if (!hit) pins.push_back(a);
  }
  if (plan_.on && used < plan_.base && used < plan_.text.size() && !full) plan_.ghost = false;
  for (int pass = 0; pass < 2; pass++) {
  dec_.decode(keys_, pins, ctx_, o);
  path_ = dec_.best();
  if (cfg_->fixTypos && !noFix_) {                   // 另外算一次「可能按錯鍵」的整句，明顯較合理才採用
    DecodeOptions t = o; t.typo = true; t.layout = cfg_->layout; t.beam = 36; t.typoEnd = settled_ ? int(keys_.size()) : openRun();
    for (int round = 0; round < 3; round++) {
      fix_.decode(keys_, pins, ctx_, t);
      std::vector<Word> p = fix_.best(); bool any = false; const size_t kept = t.keep.size();
      for (const Word& w : p) if (w.han()) { int a = w.s; for (size_t q = 0; q < w.text.size() && q < w.ends.size(); q++) {
        if (isTypo(a, w.ends[q], w.text[q])) {
          any = true;                                 // 原本就打出數字的地方不可改（一月不能變七月）
          for (const Word& z : path_) if (z.han() && z.s <= a && a < z.e) { int b = z.s; for (size_t r = 0; r < z.text.size() && r < z.ends.size(); r++) { if (b == a && numeral(z.text[r])) t.keep.push_back(a); b = z.ends[r]; } }
        }
        a = w.ends[q]; } }
      if (t.keep.size() != kept) continue;
      if (any) path_.swap(p);
      break;
    }
  }
  if (!noFix_) {                                      // 看同一句裡較遠的詞，重新挑同音詞
    size_t a = before_.size(); while (a > 0 && before_.size() - a < 40 && !sentenceEnd(before_[a - 1])) a--;
    std::vector<int> bw; for (size_t i = a; i < before_.size();) { if (!isHan(before_[i])) { i++; bw.push_back(-1); continue; } size_t j = i; while (j < before_.size() && isHan(before_[j])) j++; for (int w : dec_.segment(before_.substr(i, j - i))) bw.push_back(w); i = j; }
    dec_.rerank(path_, ctx_, bw, [&](size_t i) { const Word& w = path_[i]; for (const Pin& p : pins) if (p.s < w.e && w.s < p.e) return true; int x = w.s; for (size_t q = 0; q < w.text.size() && q < w.ends.size(); q++) { if (isTypo(x, w.ends[q], w.text[q])) return true; x = w.ends[q]; } return false; });
  }
  if (pass || noFix_) break;
  std::vector<Pin> addr = addressPins(); bool need = false;
  for (const Pin& p : addr) for (const Word& w : path_) { int x = w.s; for (size_t q = 0; q < w.text.size() && q < w.ends.size(); q++) { if (x == p.s && w.ends[q] == p.e && w.text[q] != p.c) need = true; x = w.ends[q]; } }
  if (!need) break;
  auto cross = [](const Pin& p, const Pin& q) { return p.s < q.e && q.s < p.e; };
  addr.erase(std::remove_if(addr.begin(), addr.end(), [&](const Pin& p) { for (const Pin& q : user_) if (cross(p, q)) return true; return false; }), addr.end());
  pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const Pin& p) { for (const Pin& q : addr) if (cross(p, q)) return true; return false; }), pins.end());
  if (addr.empty()) break;
  pins.insert(pins.end(), addr.begin(), addr.end());
  }
  buildCells();
  ghost_.clear(); ghostSrc_ = GHOST_NONE;
  computePhrase();
  if (phrase_.empty()) historyGhost();                 // 你自己常打的話優先，不讓 AI 的猜測蓋掉
  if (phrase_.empty() && ghost_.empty() && plan_.on && plan_.ghost && full && used >= plan_.base && used < plan_.text.size() && cfg_->aiGhost && cur_ == int(keys_.size())) {
    // 只有在目前顯示的文字與 AI 句子一致時才接續
    std::u16string t; for (const Cell& c : cells_) t += c.raw ? std::u16string(1, u'\0') : c.t;
    bool same = t.size() == used;
    for (size_t i = 0; same && i < used; i++) if (t[i] != 0 && t[i] != plan_.text[i]) same = false;
    if (same) { ghost_ = plan_.text.substr(used); ghostSrc_ = GHOST_AI; }
  }
  if (plan_.on && !full) plan_.ghost = false;
  if (phrase_.empty() && ghost_.empty()) localGhost();
  computeHints();
  if (candOpen_ && !symMode_) closeCandidates();
  refreshView();
}

int Session::openRun() const {
  const int n = int(keys_.size()); int p = cur_, seen = 0;
  if (!typing_ || !pendingAt(cur_)) return n;
  while (p > 0 && keys_[size_t(p - 1)].sym() && !(seen >> keys_[size_t(p - 1)].t & 1) && (p == cur_ || !keys_[size_t(p)].brk)) { seen |= 1 << keys_[size_t(p - 1)].t; p--; }
  return p;
}
void Session::tally(int* toned, int* loose, bool open) const {
  // 兩個聲調（或文字、游標邊界）之間：同一類符號最多出現幾次，就至少有幾個音節
  int c[4] = {0, 0, 0, 0}; *toned = *loose = 0; const size_t n = keys_.size();
  for (size_t i = 0; i <= n; i++) {
    const bool end = i == n || keys_[i].t == K_LIT || keys_[i].toneEnd() || (keys_[i].brk && i > 0 && keys_[i - 1].sym());
    if (end) { int m = std::max(c[1], std::max(c[2], c[3])); if (m) { if (i < n && keys_[i].toneEnd()) { (*toned)++; *loose += m - 1; } else *loose += (i == n && open) ? m - 1 : m; } c[1] = c[2] = c[3] = 0; }
    if (i < n && keys_[i].sym()) c[keys_[i].t]++;
  }
}
bool Session::settle() {
  if (!canSettle()) return false;
  settled_ = true; View a = view_; update();
  return a.preedit != view_.preedit || a.attr != view_.attr || a.ghost != view_.ghost;
}
bool Session::undoFix() {
  if (keys_.empty()) return false;
  if (enRev_ && rev_ == enRev_) { keys_ = enKeys_; user_ = enPins_; cur_ = int(keys_.size()); typing_ = false; enRev_ = 0; rev_++; update(); return true; }      // 剛採用的英文修正
  bool had = fixes() > 0; if (plan_.on) for (uint8_t x : plan_.changed) had = had || x;
  if (!had) return false;
  noFix_ = true; plan_ = Plan(); rev_++; update(); return true;
}

void Session::buildCells() {
  cells_.clear();
  for (size_t w = 0; w < path_.size(); w++) {
    const Word& x = path_[w];
    if (x.id == -2 || x.ends.size() != x.text.size()) { cells_.push_back({x.s, x.e, x.text, int(w), true}); continue; }
    int a = x.s;
    for (size_t q = 0; q < x.text.size(); q++) { cells_.push_back({a, x.ends[q], std::u16string(1, x.text[q]), int(w), false, x.han() && isTypo(a, x.ends[q], x.text[q])}); a = x.ends[q]; }
  }
  // 正在輸入的音節以注音顯示
  if (typing_ && pendingAt(cur_)) {
    int c = cellEndingAt(cur_);
    if (c >= 0) { Cell& z = cells_[size_t(c)]; z.raw = true; z.fixed = false; z.t.clear(); for (int t = K_INI; t <= K_FIN; t++) for (int k = z.s; k < z.e; k++) if (keys_[size_t(k)].t == t) z.t += symChar(keys_[size_t(k)]); }   // 依聲母、介音、韻母的順序顯示
  }
}

LmState Session::leftStateOf(int key) const {
  LmState st = ctx_;
  for (const Word& w : path_) {
    if (w.s >= key) break;
    if (w.e <= key) {
      LmState ns; int id = w.id >= 0 ? w.id : w.id == -1 && !w.text.empty() ? dec_.litWord(w.text[0]) : int(W_UNK);
      if ((id == W_ENG || id == W_NUM) && st.w1 == id) continue;
      if (id < m_.nWords()) m_.score(st, id, &ns); else { ns.w1 = id; ns.bi = -1; }
      st = ns;
    } else {
      std::u16string t; for (size_t q = 0; q < w.ends.size() && q < w.text.size(); q++) if (w.ends[q] <= key) t += w.text[q];
      st = dec_.advance(st, t); break;
    }
  }
  return st;
}

std::u16string Session::sentencePrefix() const {
  std::u16string t; for (const Word& w : path_) t += w.text;
  size_t p = t.size(); while (p > 0 && !boundary(t[p - 1])) p--;
  if (p > 0) return t.substr(p);
  size_t q = before_.size(); while (q > 0 && !boundaryAt(before_, q - 1) && before_.size() - q < 30) q--;
  return before_.substr(q) + t;
}

bool Session::historyGhost() {
  if (!cfg_->ghostLocal || !cfg_->learn || !u_ || cur_ != int(keys_.size()) || path_.empty() || !path_.back().han()) return false;
  float conf = 0; std::u16string r = u_->completeSentence(sentencePrefix(), &conf);
  if (r.empty() || conf < 0.45f) return false;
  ghost_ = r; ghostSrc_ = GHOST_HISTORY; return true;
}
void Session::localGhost() {
  if (!cfg_->ghostLocal || cur_ != int(keys_.size()) || path_.empty() || !path_.back().han()) return;
  size_t han = 0; for (const Word& w : path_) if (w.han()) han += w.text.size();
  if (han + before_.size() < 2) return;
  float conf = 0; std::u16string r = dec_.predict(path_, ctx_, 0.42f, 8, &conf);
  if (!r.empty()) { ghost_ = r; ghostSrc_ = GHOST_LOCAL; }
}

bool Session::sounds(int s, int e, char16_t c) const {
  Syl y{}; for (int k = s; k < e; k++) { const Key& q = keys_[size_t(k)]; if (q.t == K_INI) y.i = q.v; else if (q.t == K_MED) y.m = q.v; else if (q.t == K_FIN) y.f = q.v; else if (q.t == K_TONE) y.t = q.v; else if (q.t == K_END) y.t = 1; else return false; }
  const std::vector<Model::Reading>* r = m_.readings(c); if (!r) return false;
  for (const Model::Reading& x : *r) { Syl z = sylDecode(m_.sylCodeAt(x.syl)); if (z.i == y.i && z.m == y.m && z.f == y.f && (!y.t || z.t == y.t)) return true; }
  return false;
}

// 固定常用語：句尾的字和代號相同，或（選到別的同音字時）讀音完全相同
void Session::computePhrase() {
  phrase_.clear(); phraseLen_ = 0;
  if (cfg_->phrases.empty() || cur_ != int(keys_.size()) || path_.empty()) return;
  struct C { char16_t c; int s, e; }; std::vector<C> v;
  for (size_t w = path_.size(); w-- > 0 && v.size() < 16;) { const Word& x = path_[w]; if (x.id == -2 || x.ends.size() != x.text.size()) break; for (size_t q = x.text.size(); q-- > 0;) v.push_back({x.text[q], q ? x.ends[q - 1] : x.s, x.ends[q]}); }
  auto low = [](char16_t c) { return c >= 'A' && c <= 'Z' ? char16_t(c + 32) : c; };
  for (int pass = 0; pass < 2; pass++) for (auto& p : cfg_->phrases) {
    const std::u16string& t = p.first; if (t.size() < 2 || t.size() > v.size() || t.size() <= phraseLen_ || p.second.empty()) continue;
    bool ok = true;
    for (size_t i = 0; ok && i < t.size(); i++) { const C& z = v[t.size() - 1 - i]; ok = low(z.c) == low(t[i]) || (pass && keys_[size_t(z.s)].t != K_LIT && keys_[size_t(z.e - 1)].toneEnd() && sounds(z.s, z.e, t[i])); }
    if (ok) { phrase_ = p.second; phraseLen_ = t.size(); }
  }
}

// 地址：路名後面接「數字＋段／巷／弄／號／樓」時，照地址來解讀（二零六巷，不是二零六項）
std::vector<Pin> Session::addressPins() const {
  std::vector<Pin> out; struct C { char16_t c; int s, e; bool lit; }; std::vector<C> v;
  for (const Word& w : path_) { if (w.id == -2 || w.ends.size() != w.text.size()) { v.push_back({0, w.s, w.e, true}); continue; } int a = w.s; for (size_t q = 0; q < w.text.size(); q++) { v.push_back({w.text[q], a, w.ends[q], keys_[size_t(a)].t == K_LIT}); a = w.ends[q]; } }
  static const std::u16string NUM = u"零一二三四五六七八九十百";
  auto digit = [](char16_t c) { return (c >= '0' && c <= '9') || (c >= u'０' && c <= u'９'); };
  auto isRoad = [](const std::u16string& t) {        // 結尾是路名嗎（排除網路、走路…）
static const char16_t* NOT[] = {u"網路", u"走路", u"馬路", u"道路", u"通路", u"電路", u"線路", u"鐵路", u"公路", u"思路", u"條路", u"段路", u"的路", u"沿路", u"管路", u"迴路", u"逛街", u"上街", u"條街", u"的街"};
    const size_t n = t.size(); if (n < 2) return false; const char16_t c = t[n - 1];
    if (c == u'道') return t[n - 2] == u'大'; if (c != u'路' && c != u'街') return false;
    if (!isHan(t[n - 2])) return false; if (t[n - 2] == u'一' && (n < 4 || !isHan(t[n - 3]) || !isHan(t[n - 4]))) return false;      // 中山一路可以，「一路」不算
    for (auto* x : NOT) if (t.compare(n - 2, 2, x) == 0) return false; return true; };
  auto num = [&](size_t i, char16_t* c) { if (i >= v.size()) return false; if (v[i].lit) { *c = v[i].c; return digit(v[i].c); } for (char16_t x : NUM) if (v[i].c == x || sounds(v[i].s, v[i].e, x)) { *c = x; return true; } return false; };
  auto is = [&](size_t i, char16_t c) { return i < v.size() && (v[i].c == c || (!v[i].lit && sounds(v[i].s, v[i].e, c))); };
  auto parse = [&](size_t p) {                        // 從 p 開始讀（數字 單位）…
    while (p < v.size()) {
      std::vector<std::pair<size_t, char16_t>> got; size_t q = p; char16_t c = 0;
      auto nums = [&] { size_t n = 0; while (n < 6 && num(q, &c)) { got.push_back({q, c}); q++; n++; } return n > 0; };
      if (!nums()) return;
      if (is(q, u'之')) { const size_t k = q, z = got.size(); got.push_back({q++, u'之'}); if (!nums()) { q = k; got.resize(z); } }
      char16_t unit = 0; for (char16_t u : std::u16string(u"段巷弄號樓")) if (is(q, u)) { unit = u; break; }
      if (!unit) return;
      if (unit == u'巷' || unit == u'段' || unit == u'號') {      // 後面接著別的話就不是地址（中山路五項工程）；巷口、巷內可以
        static const std::u16string NEXT = u"口內底尾旁與和及到前後的";
        const size_t k = q + 1; char16_t t = 0; size_t z = k; while (z < v.size() && num(z, &t)) z++;
        const bool more = z > k && (z >= v.size() || is(z, u'弄') || is(z, u'號') || is(z, u'樓') || is(z, u'之') || (unit == u'段' && is(z, u'巷')));      // 後面的數字也要像地址（一項一項檢查不是）
        const bool open = k >= v.size() || v[k].lit || more || (unit == u'號' && is(k, u'之'));
        if (v[q].c != unit && !open && (unit == u'段' || NEXT.find(v[k].c) == std::u16string::npos || (unit == u'巷' && v[k].c == u'的'))) return;
      }
      got.push_back({q++, unit});
      if ((unit == u'號' || unit == u'樓') && is(q, u'之')) { const size_t k = q, z = got.size(); got.push_back({q++, u'之'}); if (!nums()) { q = k; got.resize(z); } }
      for (auto& g : got) if (!v[g.first].lit) { Pin x; x.s = v[g.first].s; x.e = v[g.first].e; x.c = g.second; x.hard = true; out.push_back(x); }
      p = q;
    }
  };
  std::u16string t = before_.size() > 40 ? before_.substr(before_.size() - 40) : before_;
  { static const std::u16string IN = u"零一二三四五六七八九十百段巷弄號樓之"; size_t n = t.size(); while (n > 0 && (digit(t[n - 1]) || IN.find(t[n - 1]) != std::u16string::npos)) n--; if (isRoad(t.substr(0, n))) parse(0); }
  for (size_t i = 0; i < v.size(); i++) { t += v[i].c; if (isRoad(t)) parse(i + 1); }
  return out;
}

void Session::computeHints() {
  hints_.clear();
  if (!cfg_->hintBar || path_.empty() || cur_ != int(keys_.size())) return;
  const Word& w = path_.back();
  if (!w.han() || w.text.size() > 5) return;
  bool abbr = false; int a = w.s;
  for (int e : w.ends) { bool one = e - a == 1 && keys_[size_t(a)].t == K_INI; abbr = abbr || one; a = e; }
  if (!abbr || (w.ends.size() == 1 && path_.size() == 1 && w.e - w.s == 1 && style_ > 0.6f)) return;
  std::vector<Candidate> c = dec_.candidates(w.s, w.e, leftStateOf(w.s), {});
  for (const Candidate& x : c) { if (x.text == w.text) continue; hints_.push_back(x.text); if (hints_.size() >= 5) break; }
}

std::u16string Session::fullText() const { std::u16string t; for (const Word& w : path_) t += w.text; return t; }

// 以中文字（與自動補的標點）為界，把組字切成一段一段的英數（seg 比 han 多一段）；marks＝false 時自動補的標點算在英數裡
bool Session::englishParts(EnParts* o, std::vector<std::pair<int, int>>* at, bool marks) const {
  o->han.clear(); o->seg.clear(); if (at) at->clear(); if (keys_.empty() || candOpen_) return false;
  int from = 0; auto cut = [&](int to) { std::u16string t; for (int k = from; k < to; k++) t += keys_[size_t(k)].ch; o->seg.push_back(t); if (at) at->push_back({from, to}); };
  for (const Word& w : path_) { int a = w.s; if (w.ends.size() != w.text.size()) return false; for (size_t q = 0; q < w.text.size(); q++) { if (keys_[size_t(a)].t != K_LIT || (marks && keys_[size_t(a)].aut)) { cut(a); o->han += w.text[q]; from = w.ends[q]; } a = w.ends[q]; } }
  cut(int(keys_.size())); return true;
}
bool Session::applyEnglish(const EnParts& was, const std::u16string& fixed) {
  EnParts now; std::vector<std::pair<int, int>> at; if (!englishParts(&now, &at, true) || now.seg != was.seg || now.han.size() != was.han.size()) return false;      // 英文已經不一樣了
  std::vector<std::u16string> to;
  auto split = [&](const std::u16string& han) {
    size_t h = 0; to.assign(1, u""); for (char16_t c : fixed) { if (h < han.size() && c == han[h]) { h++; to.emplace_back(); } else if (isHan(c)) return false; else to.back() += c < ' ' ? u' ' : c; }
    return h == han.size();
  };
  if (!split(was.han) && !(now.han == was.han && englishParts(&now, &at, false) && split(now.han))) return false;      // 自動補的標點也可能一起被改（，→ ,）
  if (to == now.seg) return false;
  const std::vector<Key> keys = keys_; const std::vector<Pin> pins = user_;
  for (size_t i = at.size(); i-- > 0;) {
    if (now.seg[i] == to[i]) continue;
    const int s = at[i].first, d = int(to[i].size()); eraseKeys(s, at[i].second); for (Pin& p : user_) if (p.s >= s) { p.s += d; p.e += d; }
    std::vector<Key> add; for (char16_t c : to[i]) { Key k; k.t = K_LIT; k.ch = c; add.push_back(k); }
    keys_.insert(keys_.begin() + s, add.begin(), add.end()); if (s + d < int(keys_.size())) keys_[size_t(s + d)].brk = true;
  }
  cur_ = int(keys_.size()); typing_ = false; plan_.on = false; rev_++; update();
  // 中文維持原樣（先前 AI 或規則改好的字，不因重新計算而跑掉）
  std::u16string han; for (char16_t c : now.han) if (isHan(c)) han += c;
  bool moved = false; size_t i = 0; for (const Cell& c : cells_) { if (c.t.size() != 1 || !isHan(c.t[0]) || keys_[size_t(c.s)].t == K_LIT) continue; if (i < han.size() && c.t[0] != han[i]) { user_.push_back({c.s, c.e, han[i], true, 0.f}); moved = true; } i++; }
  if (moved) update();
  enKeys_ = keys; enPins_ = pins; enRev_ = rev_; return true;
}

void Session::refreshView() {
  View v; v.chinese = chinese_;
  std::vector<uint8_t> chg;                        // AI 更正過的字（以鍵起點對應）
  if (plan_.on) {
    size_t used; bool full; std::vector<Pin> pp = planPins(&used, &full);
    chg.assign(keys_.size() + 1, 0);
    size_t idx = 0; int p = 0;
    for (const Pin& q : pp) { while (p < q.s) { p++; idx++; } if (idx < plan_.changed.size() && plan_.changed[idx]) chg[size_t(q.s)] = 1; p = q.e; idx++; }
  }
  size_t pi = 0;
  for (size_t i = 0; i < cells_.size(); i++) {
    const Cell& c = cells_[i];
    if (c.s < cur_ && c.e <= cur_) v.caret = int(v.preedit.size() + c.t.size());
    uint8_t at = c.raw ? AT_RAW : AT_TEXT;
    if (!c.raw && c.fixed) { at = AT_AI; for (const Pin& p : user_) if (p.s == c.s) at = AT_TEXT; }
    if (!c.raw && size_t(c.s) < chg.size() && chg[size_t(c.s)]) {
      bool mine = false; for (const Pin& p : user_) if (p.s == c.s) mine = true;
      if (!mine) at = AT_AI;
    }
    if (candOpen_ && !symMode_ && int(i) == focus_) { at = AT_FOCUS; v.candCaret = int(v.preedit.size()); }
    v.preedit += c.t; v.attr.insert(v.attr.end(), c.t.size(), at);
    (void)pi;
  }
  if (cur_ == 0) v.caret = 0;
  if (candOpen_) {
    v.candOpen = true;
    if (symMode_) { v.symCat = symCat_; v.symSel = sel_; v.candCaret = v.caret; }
    else {
      const int n = pageSize(), total = int(cand_.size()); v.candTotal = total; v.candRows = candAll_ ? per() : 0;
      v.candPages = (total + n - 1) / n; v.candPage = sel_ / n; v.candSel = sel_ % n;
      for (int i = v.candPage * n; i < total && i < (v.candPage + 1) * n; i++) v.cands.push_back(cand_[size_t(i)].text);
    }
  } else {
    v.hints = hints_;
    std::u16string pend;                           // 未完成音節的轉換結果也放進灰字
    if (!cells_.empty() && cells_.back().raw && cur_ == int(keys_.size()) && !path_.empty() && path_.back().han()) pend = std::u16string(1, path_.back().text.back());
    if (!phrase_.empty()) { v.ghost = u"→" + phrase_; v.ghostSrc = GHOST_PHRASE; }
    else if (!ghost_.empty()) { v.ghost = pend + ghost_; v.ghostSrc = ghostSrc_; }
    else if (!pend.empty() && (style_ < 0.6f || loose_ > 0)) { v.ghost = pend; v.ghostSrc = GHOST_LOCAL; }
    if (keys_.empty() && !idleGhost_.empty()) { v.ghost = idleGhost_; v.ghostSrc = GHOST_AI; }
  }
  view_ = v;
}

void Session::closeCandidates() { candOpen_ = false; symMode_ = false; cand_.clear(); sel_ = 0; }
void Session::closePanel() { if (candOpen_) { closeCandidates(); refreshView(); } }

// ---- 全頁符號表 ----
void Session::openSymbols() { candOpen_ = true; symMode_ = true; sel_ = 0; symCat_ = 0; cand_.clear(); }
void Session::symbolCategory(int c) { if (!candOpen_ || !symMode_) return; const int n = int(symCats().size()); symCat_ = (c % n + n) % n; sel_ = 0; refreshView(); }
void Session::symbolMove(int vk) {
  const int total = int(symText(symCat_).size());
  if (vk == VK_LEFT_) sel_ = (sel_ + total - 1) % total;
  else if (vk == VK_RIGHT_) sel_ = (sel_ + 1) % total;
  else {
    const std::vector<SymRow> rows = symRows(symCat_); const int n = int(rows.size()); int at = 0; while (at + 1 < n && rows[size_t(at) + 1].start <= sel_) at++;
    const int col = sel_ - rows[size_t(at)].start; at = (at + (vk == VK_UP_ ? n - 1 : 1)) % n; sel_ = rows[size_t(at)].start + std::min(col, rows[size_t(at)].count - 1);
  }
}
void Session::symbolPick(int i, std::u16string* commit, bool keep) {
  const std::u16string& t = symText(symCat_); if (i < 0 || i >= int(t.size())) return;
  const bool comp = !keys_.empty(); const int cat = symCat_;
  if (comp) { Key k; k.t = K_LIT; k.ch = t[size_t(i)]; typing_ = false; insertKey(k); closeCandidates(); update(); }
  else { *commit += t[size_t(i)]; before_ += t[size_t(i)]; ctx_ = dec_.contextState(before_); rev_++; closeCandidates(); }      // 沒有在組字：直接送進文件
  if (keep) { openSymbols(); symCat_ = cat; sel_ = i; }
  refreshView();
}
void Session::expandCandidates(bool on) { if (candOpen_ && !symMode_) { candAll_ = on; refreshView(); } }

void Session::openCandidates(int cell) {
  if (cell < 0 || cell >= int(cells_.size())) return;
  const Cell& z0 = cells_[size_t(cell)];
  if (keys_[size_t(z0.s)].t == K_LIT) {
    const char16_t cur = keys_[size_t(z0.s)].ch; const char16_t* v = variantsOf(cur); if (!v) return;
    focus_ = cell; candOpen_ = true; symMode_ = false; candAll_ = false; sel_ = 0; cand_.clear();
    std::u16string list; if (isMark(cur)) list = u"，。？！、；：";           // 句子的標點可以互換（自動補的「？」按 ↓ 就能改成「，」）
    for (; *v; v++) if (list.find(*v) == std::u16string::npos) list += *v;
    for (char16_t x : list) if (x != cur) { Candidate c; c.text = std::u16string(1, x); c.s = z0.s; c.e = z0.e; c.ends = {z0.e}; cand_.push_back(c); }
    if (cand_.empty()) closeCandidates();
    return;
  }
  focus_ = cell; candOpen_ = true; symMode_ = false; sel_ = 0; candAll_ = cfg_->candFull;
  loadCandidates();
  if (cand_.empty()) closeCandidates();
}

void Session::loadCandidates() {
  cand_.clear();
  const Cell& c = cells_[size_t(focus_)];
  std::vector<Candidate> words, chars;
  auto rightOf = [&](int key) { std::vector<Word> r; for (const Word& w : path_) if (w.s >= key) r.push_back(w); return r; };
  auto have = [&](std::vector<Candidate>& v, const Candidate& x) { for (auto& y : v) if (y.text == x.text && y.s == x.s && y.e == x.e) return true; return false; };
  if (c.fixed) {
    auto lit = [&](const std::u16string& t, int s, int e, std::vector<int> ends) { Candidate x; x.text = t; x.s = s; x.e = e; x.ends = std::move(ends); if (x.text != c.t && !have(cand_, x)) cand_.push_back(x); };
    std::vector<Candidate> raw; for (auto& x : dec_.candidates(c.s, -1, leftStateOf(c.s), rightOf(c.e))) if (x.text.size() == 1 && x.e == c.e) raw.push_back(x);
    for (size_t i = 0; i < raw.size() && i < 4; i++) lit(raw[i].text, c.s, c.e, {c.e});
    int syl = -1; dec_.typoCost(keys_, c.s, c.e, c.t[0], cfg_->layout, &syl);
    for (int w : dec_.charsOf(syl)) lit(m_.word(w), c.s, c.e, {c.e});
    if (!cand_.empty()) return;
  }
  // 1) 目前這個詞的同範圍替代
  const Word* cw = c.word < int(path_.size()) ? &path_[size_t(c.word)] : nullptr;
  if (cw && cw->text.size() > 1) for (auto& x : dec_.candidates(cw->s, cw->e, leftStateOf(cw->s), rightOf(cw->e))) if (x.text != cw->text) words.push_back(x);
  // 2) 從焦點字開始、或在焦點字結束的其他詞
  std::vector<Candidate> more;
  for (auto& x : dec_.candidates(c.s, -1, leftStateOf(c.s), rightOf(c.e))) {
    if (x.text.size() == 1) { if (x.e == c.e) chars.push_back(x); }
    else more.push_back(x);
  }
  if (focus_ > 0) for (int b = focus_ - 1; b >= 0 && b >= focus_ - 3; b--) {
    if (keys_[size_t(cells_[size_t(b)].s)].t == K_LIT) break;
    for (auto& x : dec_.candidates(cells_[size_t(b)].s, c.e, leftStateOf(cells_[size_t(b)].s), rightOf(c.e))) if (x.text.size() > 1) more.push_back(x);
  }
  // 每個字都打了聲調的話，字數就很清楚了：不列「把一個音拆成兩個字」的詞（兩點→兩瞪眼）
  auto splits = [&](const Candidate& x) { size_t tones = 0, n = 0; for (int i = x.s; i < x.e; i++) tones += keys_[size_t(i)].toneEnd(); for (auto& z : cells_) n += z.s >= x.s && z.e <= x.e; return tones == n && x.text.size() != n; };
  words.erase(std::remove_if(words.begin(), words.end(), splits), words.end()); more.erase(std::remove_if(more.begin(), more.end(), splits), more.end());
  for (auto& x : more) x.score /= float(x.text.size());
  std::stable_sort(more.begin(), more.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
  std::u16string whole; std::vector<int> off; for (auto& z : cells_) { off.push_back(int(whole.size())); whole += z.t; }
  auto unchanged = [&](const Candidate& x) { int a = cellStartingAt(x.s); return a >= 0 && size_t(off[size_t(a)]) + x.text.size() <= whole.size() && whole.compare(size_t(off[size_t(a)]), x.text.size(), x.text) == 0 && !cells_[size_t(a)].raw; };
  // 詞只列「打法完全符合」且夠常用的，避免把單字擠到後面幾頁
  const bool single = !cw || cw->text.size() <= 1;
  size_t nw = 0;
  for (auto& x : words) { if (nw >= 6) break; if (x.cost > 2.5f && nw >= 2) continue; if (!have(cand_, x)) { cand_.push_back(x); nw++; } }
  std::stable_sort(chars.begin(), chars.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
  { size_t n = 0; for (auto& x : chars) { if (n >= 2) break; if (x.text != c.t && !have(cand_, x)) { cand_.push_back(x); n++; } } }          // 最可能的同音字排在跨到隔壁字的詞前面：「再試一次」的「再」按 ↓，第一個就是「在」
  size_t lim = cand_.size() + (single ? 2 : 3);
  for (auto& x : more) { if (cand_.size() >= lim) break; if (x.cost > 0.8f || x.score < -9.5f) continue; if (!have(cand_, x) && !unchanged(x)) cand_.push_back(x); }
  // 3) 單字：讀音完全相同的先列完，再列聲調或發音相近的；目前的字放最後，讓第一個就是最可能想換成的字
  if (chars.size() > size_t(per())) std::stable_partition(chars.begin() + per(), chars.end(), [&](const Candidate& x) { return sounds(x.s, x.e, x.text[0]); });
  std::vector<Candidate> cur;
  for (auto& x : chars) { if (!c.raw && x.text == c.t) cur.push_back(x); else if (!have(cand_, x)) cand_.push_back(x); }
  size_t at = std::min(cand_.size(), size_t(std::max(1, cfg_->perPage)) - 1);
  if (cand_.empty()) at = 0;
  if (!cur.empty()) cand_.insert(cand_.begin() + long(at), cur[0]);
}

void Session::pick(int idx) {
  if (idx < 0 || idx >= int(cand_.size())) return;
  Candidate c = cand_[size_t(idx)];
  if (keys_[size_t(c.s)].t == K_LIT) { keys_[size_t(c.s)].ch = c.text[0]; keys_[size_t(c.s)].aut = 0; rev_++; typing_ = false; if (cfg_->jumpEnd || fromEnd_) cur_ = int(keys_.size()); if (plan_.on) plan_.on = false; closeCandidates(); update(); return; }
  std::vector<Pin> np;
  for (const Pin& p : user_) if (p.e <= c.s || p.s >= c.e) np.push_back(p);
  int a = c.s;
  for (size_t q = 0; q < c.text.size(); q++) { np.push_back({a, c.ends[q], c.text[q], true, 0.f}); a = c.ends[q]; }
  user_.swap(np);
  // 選定範圍的邊界固定下來
  if (c.e < int(keys_.size()) && keys_[size_t(c.e)].sym()) keys_[size_t(c.e)].brk = true;
  if (c.s > 0 && keys_[size_t(c.s)].sym()) keys_[size_t(c.s)].brk = true;
  if (cfg_->jumpEnd || fromEnd_) cur_ = int(keys_.size()); else cur_ = c.e;
  typing_ = false; rev_++;
  if (plan_.on) plan_.on = false;              // 使用者改了字，舊的 AI 句子不再可靠
  closeCandidates(); update();
}

bool Session::selectCandidate(int i, std::u16string* commit, bool keep) {
  if (!candOpen_) return false;
  if (symMode_) { symbolPick(i, commit, keep); return true; }
  const int n = pageSize(); pick(sel_ / n * n + i);
  return true;
}

bool Session::correctCell(int i, char16_t c) {
  if (i < 0 || i >= int(cells_.size()) || cells_[size_t(i)].raw) return false;
  const Cell z = cells_[size_t(i)]; std::vector<Pin> np;
  for (const Pin& p : user_) if (p.e <= z.s || p.s >= z.e) np.push_back(p);
  np.push_back({z.s, z.e, c, true, 0.f}); user_.swap(np); rev_++; update(); return true;
}

int Session::suspicious() const {               // 最沒把握的詞：與次佳替代分數最接近者
  int best = -1; float bm = 1e9f;
  for (size_t i = cells_.size(); i-- > 0;) if (cells_[i].fixed) { bool mine = false; for (const Pin& p : user_) mine = mine || p.s == cells_[i].s; if (!mine) return int(i); }
  for (size_t w = 0; w < path_.size(); w++) {
    const Word& x = path_[w];
    if (!x.han()) continue;
    bool mine = false; for (const Pin& p : user_) if (p.s >= x.s && p.e <= x.e) mine = true;
    if (mine) continue;
    std::vector<Word> r(path_.begin() + long(w) + 1, path_.end());
    float cs = -1e9f, as = -1e9f;
    for (auto& c : dec_.candidates(x.s, x.e, leftStateOf(x.s), r)) { if (c.text == x.text) cs = std::max(cs, c.score); else as = std::max(as, c.score); }
    if (cs < -1e8f || as < -1e8f) continue;
    if (cs - as < bm) { bm = cs - as; best = int(w); }
  }
  if (best < 0) return -1;
  return cellStartingAt(path_[size_t(best)].s);
}

void Session::learnPath(const std::vector<Word>& path) {
  if (!u_ || !cfg_->learn) return;
  std::vector<UserModel::Item> it;
  size_t used; bool full; std::vector<Pin> pp = planPins(&used, &full);
  auto aiChanged = [&](int s) { size_t idx = 0; int p = 0; for (const Pin& q : pp) { while (p < q.s) { p++; idx++; } if (q.s == s) return idx < plan_.changed.size() && plan_.changed[idx] != 0; p = q.e; idx++; } return false; };
  for (const Word& w : path) {
    UserModel::Item x; x.user = false; x.han = w.han(); x.w = 0.5f;
    if (!w.han()) {
      if (w.id == -2) { x.text = u"<unk>"; }
      else { int lw = dec_.litWord(w.text.empty() ? u' ' : w.text[0]); x.text = m_.word(lw); }
      if (!it.empty() && it.back().text == x.text) continue;
      it.push_back(x); continue;
    }
    x.text = w.text; int a = w.s;
    for (size_t q = 0; q < w.text.size() && q < w.ends.size(); q++) {
      int y = -1; if (isTypo(a, w.ends[q], w.text[q])) dec_.typoCost(keys_, a, w.ends[q], w.text[q], cfg_->layout, &y); if (y < 0) y = dec_.matchSyl(keys_, a, w.ends[q], w.text[q]); x.syl.push_back(uint16_t(y < 0 ? 0 : y));
      for (const Pin& p : user_) if (p.s == a && p.e == w.ends[q]) { x.user = true; x.w = 3.f; }
      if (!x.user && aiChanged(a)) x.w = 1.5f;
      a = w.ends[q];
    }
    it.push_back(x);
  }
  std::u16string prev = ctx_.w1 >= 0 && ctx_.w1 < m_.nWords() ? m_.word(ctx_.w1) : u"<s>";
  u_->learn(it, prev);
}

std::u16string Session::takeAll(bool withGhost) {
  if (!withGhost && !keys_.empty() && keys_.back().aut && keys_.back().ch == u'，') { keys_.back().ch = u'。'; update(); }      // 句尾自動補的逗號改成句號
  std::u16string t = fullText(); const std::u16string typed = t; const bool phrase = withGhost && !phrase_.empty();
  if (phrase) t = t.substr(0, t.size() - std::min(t.size(), phraseLen_)) + phrase_; else if (withGhost) t += ghost_;
  bool picked = false; for (const Pin& p : user_) picked = picked || p.hard;
  if (picked && u_ && cfg_->learn) {               // 使用者改過字：找出原本會選什麼，把那個偏好拿掉
    std::vector<Word> mine = path_; DecodeOptions o; o.spaceTone = 6.5f; dec_.decode(keys_, {}, ctx_, o); std::u16string prev = ctx_.w1 >= 0 && ctx_.w1 < m_.nWords() ? m_.word(ctx_.w1) : u"<s>";
    for (const Word& w : dec_.best()) { bool same = false; for (const Word& z : mine) same = same || (z.s == w.s && z.e == w.e && z.text == w.text); if (w.han() && !same) u_->unlearn(prev, w.text); prev = w.text; }
  }
  log_.clear(); for (const Key& q : keys_) log_ += q.t == K_END ? "␣" : q.t == K_LIT ? (q.ch == ' ' ? "_" : toUtf8(std::u16string(1, q.ch))) : toUtf8(std::u16string(1, symChar(q))); log_ += " => " + toUtf8(phrase ? typed + u"（常用語）" : t);
  learnPath(path_);
  // 以標點切成句子，記住常打的話
  std::u16string all = before_ + t; size_t start = before_.size();
  while (start > 0 && !boundaryAt(before_, start - 1) && before_.size() - start < 30) start--;
  std::u16string s;
  for (size_t i = start; i <= all.size(); i++) {
    if (i == all.size() || boundary(all[i])) { if (u_ && cfg_->learn && !phrase && i > before_.size()) u_->addSentence(s); s.clear(); }
    else s += all[i];
  }
  // 更新打字習慣
  int toned = 0, none = 0; tally(&toned, &none, false);
  if (toned + none > 0) style_ = 0.6f * style_ + 0.4f * float(toned) / float(toned + none);
  before_ = all.size() > 240 ? all.substr(all.size() - 240) : all;
  ctx_ = dec_.contextState(before_);
  keys_.clear(); user_.clear(); cur_ = 0; typing_ = false; plan_ = Plan(); ghost_.clear(); phrase_.clear(); idleGhost_.clear(); rev_++;
  closeCandidates(); update();
  return t;
}

void Session::flush(std::u16string* commit) { if (!keys_.empty()) *commit += takeAll(false); idleGhost_.clear(); closeCandidates(); refreshView(); }

void Session::reset() {
  keys_.clear(); user_.clear(); cur_ = 0; typing_ = false; plan_ = Plan(); ghost_.clear(); phrase_.clear(); idleGhost_.clear(); rev_++;
  closeCandidates(); update();
}

void Session::setBefore(const std::u16string& t) {
  if (!keys_.empty()) return;
  if (t == before_) return;
  before_ = t.size() > 240 ? t.substr(t.size() - 240) : t;
  ctx_ = dec_.contextState(before_); rev_++;
}
void Session::forgetContext() { if (keys_.empty()) { before_.clear(); ctx_ = LmState(); idleGhost_.clear(); refreshView(); } }
void Session::dropGhost() { idleGhost_.clear(); ghost_.clear(); phrase_.clear(); refreshView(); }

void Session::toggleMode(std::u16string* commit) { (void)commit; chinese_ = !chinese_; typing_ = false; closeCandidates(); idleGhost_.clear(); update(); }

void Session::trimLong(std::u16string* commit) {
  // 太長時先送出最前面到標點為止的部分
  int han = 0; for (const Cell& c : cells_) han += c.raw ? 0 : 1;
  if (han < cfg_->maxLen || cur_ != int(keys_.size())) return;
  int cut = -1;
  for (size_t i = 0; i < path_.size() && i + 8 < path_.size(); i++) if (!path_[i].han() && !path_[i].text.empty() && boundary(path_[i].text[0])) cut = int(i);
  if (cut < 0) cut = int(path_.size()) / 2;
  std::vector<Word> head(path_.begin(), path_.begin() + cut + 1);
  int k = head.back().e;
  std::u16string t; for (const Word& w : head) t += w.text;
  learnPath(head);
  *commit += t;
  before_ += t; if (before_.size() > 240) before_ = before_.substr(before_.size() - 240);
  ctx_ = dec_.contextState(before_);
  eraseKeys(0, k);
  if (!keys_.empty()) keys_[0].brk = false;
  if (plan_.on) {
    if (plan_.text.compare(0, t.size(), t) == 0 && plan_.text.size() > t.size()) {
      plan_.text = plan_.text.substr(t.size()); plan_.base = plan_.base > t.size() ? plan_.base - t.size() : 0;
      plan_.span.clear();
      if (plan_.changed.size() > t.size()) plan_.changed.erase(plan_.changed.begin(), plan_.changed.begin() + long(t.size())); else plan_.changed.clear();
    } else plan_.on = false;
  }
  update();
}

bool Session::onKey(const KeyInput& k, std::u16string* commit) {
  if (!wouldEat(k)) {
    if (!keys_.empty()) return false;
    bool had = !idleGhost_.empty();
    idleGhost_.clear();
    // 未經輸入法處理的鍵：前文可能改變
    if (k.ch >= 0x20 && !k.ctrl && !k.alt) { before_ += k.ch; ctx_ = dec_.contextState(before_); }
    else if (k.vk == VK_BACK_) { if (!before_.empty()) before_.pop_back(); ctx_ = dec_.contextState(before_); }
    else if (k.vk == VK_RETURN_) { before_.clear(); ctx_ = LmState(); }
    else if (k.vk >= VK_PRIOR_ && k.vk <= VK_DOWN_) { before_.clear(); ctx_ = LmState(); }
    if (had) refreshView();
    return false;
  }
  const bool comp = !keys_.empty();
  if (!comp && !candOpen_ && k.vk == VK_TAB_) {                     // 接受送出後的續寫
    *commit += idleGhost_; before_ += idleGhost_; ctx_ = dec_.contextState(before_); idleGhost_.clear(); rev_++; refreshView(); return true;
  }
  idleGhost_.clear();
  // ---- 選字窗 ----
  if (symbolKey(k)) { if (candOpen_ && symMode_) closeCandidates(); else { typing_ = false; closeCandidates(); update(); openSymbols(); } refreshView(); return true; }      // 再按一次就關
  if (candOpen_ && symMode_) {
    if (!k.ctrl && k.ch > 0x20 && k.ch < 0x7F && !(k.ch >= '0' && k.ch <= '9') && !(k.ch >= 'a' && k.ch <= 'z') && !(k.ch >= 'A' && k.ch <= 'Z') && k.ch != '`') {   // `＋符號＝全形符號
      Key z; z.t = K_LIT; z.ch = fullPunct(k.ch)[0]; typing_ = false; closeCandidates(); insertKey(z); update(); trimLong(commit); return true; }
    if (k.ch >= '1' && k.ch <= '9' && !k.shift && !k.ctrl) { symbolCategory(k.ch - '1'); return true; }
    switch (k.vk) {
      case VK_LEFT_: case VK_RIGHT_: case VK_UP_: case VK_DOWN_: symbolMove(k.vk); refreshView(); return true;
      case VK_TAB_: symbolCategory(symCat_ + (k.shift ? -1 : 1)); return true;
      case VK_NEXT_: symbolCategory(symCat_ + 1); return true;
      case VK_PRIOR_: symbolCategory(symCat_ - 1); return true;
      case VK_HOME_: sel_ = 0; refreshView(); return true;
      case VK_END_: sel_ = int(symText(symCat_).size()) - 1; refreshView(); return true;
      case VK_RETURN_: case VK_SPACE_: symbolPick(sel_, commit, k.shift); trimLong(commit); return true;
      case VK_ESC_: case VK_BACK_: case VK_DELETE_: closeCandidates(); refreshView(); return true;
    }
    closeCandidates();                               // 直接打字：收起符號表，這個鍵照常處理
    if (!comp && (!chinese_ || k.caps) && k.ch >= 0x20 && k.ch < 0x7F) { *commit += k.ch; before_ += k.ch; ctx_ = dec_.contextState(before_); rev_++; refreshView(); return true; }
    refreshView();
  }
  if (candOpen_) {
    const int p = per(), n = pageSize(), total = int(cand_.size());
    if (k.ch >= '1' && k.ch <= '9' && !k.shift && !k.ctrl) { const int d = k.ch - '1', i = sel_ / p * p + d; if (d < p && i < total) pick(i); return true; }
    auto other = [&](int d) { int f = focus_ + d; while (f >= 0 && f < int(cells_.size()) && keys_[size_t(cells_[size_t(f)].s)].t == K_LIT) f += d; if (f >= 0 && f < int(cells_.size())) openCandidates(f); };
    switch (k.vk) {
      case VK_DOWN_: sel_ = (sel_ + 1) % total; refreshView(); return true;
      case VK_UP_: sel_ = (sel_ + total - 1) % total; refreshView(); return true;
      case VK_SPACE_: sel_ = (sel_ / p + 1) * p; if (sel_ >= total) sel_ = 0; refreshView(); return true;                          // 下一欄（單排時就是下一頁）
      case VK_NEXT_: sel_ = (sel_ / n + 1) * n; if (sel_ >= total) sel_ = 0; refreshView(); return true;
      case VK_PRIOR_: sel_ = sel_ >= n ? (sel_ / n - 1) * n : (total - 1) / n * n; refreshView(); return true;
      case VK_HOME_: sel_ = 0; refreshView(); return true;
      case VK_END_: sel_ = total - 1; refreshView(); return true;
      case VK_LEFT_: case VK_RIGHT_: {
        const bool right = k.vk == VK_RIGHT_;
        if (k.shift) other(right ? 1 : -1);                                       // Shift＋←→：換到隔壁的字
        else if (!candAll_) { if (right) candAll_ = total > p; else other(-1); }  // →：展開全頁；←：換到前一個字
        else if (right) { if (sel_ + p < total) sel_ += p; else if (sel_ / p < (total - 1) / p) sel_ = total - 1; else sel_ = sel_ % p; }
        else if (sel_ >= p) sel_ -= p;
        else if (!cfg_->candFull) candAll_ = false;                               // 最左欄再按 ←：收回單排
        refreshView(); return true; }
      case VK_TAB_: candAll_ = !candAll_ && total > p; refreshView(); return true;
      case VK_RETURN_: pick(sel_); return true;
      case VK_ESC_: case VK_BACK_: closeCandidates(); refreshView(); return true;
    }
    closeCandidates();
  }
  if (k.ctrl) {
    if (k.vk == 'Z') { undoFix(); return true; }
    std::u16string p = fullPunct(k.ch);
    if (!comp) { *commit += p; before_ += p; ctx_ = dec_.contextState(before_); rev_++; refreshView(); return true; }
    Key z; z.t = K_LIT; z.ch = p[0]; typing_ = false; insertKey(z); update(); trimLong(commit); return true;
  }
  switch (k.vk) {
    case VK_RETURN_: { bool raw = false; for (const Word& w : path_) raw = raw || w.id == -2; if (raw) settle(); *commit += takeAll(false); return true; }     // 還有拼不出字的注音：送出前再修一次
    case VK_ESC_: reset(); return true;
    case VK_TAB_:
      if (!view_.ghost.empty()) { *commit += takeAll(true); return true; }
      return true;                                    // 沒有灰字時由伺服器觸發 AI
    case VK_BACK_: {
      if (cur_ == 0) return true;
      if (pendingAt(cur_)) { bool keep = cur_ >= 2 && keys_[size_t(cur_ - 1)].t != K_LIT && !keys_[size_t(cur_ - 1)].brk && keys_[size_t(cur_ - 2)].sym() && keys_[size_t(cur_ - 2)].t < keys_[size_t(cur_ - 1)].t; 
        int c = cellEndingAt(cur_); bool raw = c >= 0 && cells_[size_t(c)].raw;
        if (raw && cells_[size_t(c)].e - cells_[size_t(c)].s > 1) { int d = cur_ - 1; for (int x = cells_[size_t(c)].s; x < cur_; x++) if (keys_[size_t(x)].t > keys_[size_t(d)].t) d = x; bool b0 = keys_[size_t(cells_[size_t(c)].s)].brk; int s0 = cells_[size_t(c)].s; eraseKeys(d, d + 1); for (int x = s0; x < cur_; x++) keys_[size_t(x)].brk = x == s0 && b0; typing_ = true; }
        else if (raw || c < 0) { eraseKeys(cur_ - 1, cur_); typing_ = keep; }
        else { eraseKeys(cells_[size_t(c)].s, cur_); typing_ = false; } }
      else { int c = cellEndingAt(cur_); int s = c >= 0 ? cells_[size_t(c)].s : cur_ - 1; eraseKeys(s, cur_); typing_ = false; }
      update(); return true; }
    case VK_DELETE_: { int c = cellStartingAt(cur_); if (c >= 0) { eraseKeys(cells_[size_t(c)].s, cells_[size_t(c)].e); typing_ = false; update(); } return true; }
    case VK_LEFT_: { int c = cellEndingAt(cur_); typing_ = false; if (c >= 0) cur_ = cells_[size_t(c)].s; if (k.shift) cur_ = 0; update(); return true; }
    case VK_RIGHT_: {
      if (cur_ == int(keys_.size())) {                // 句尾按 →：只接受灰字的下一個詞
        if (!ghost_.empty()) {
          std::u16string g = ghost_; size_t n = 0;
          if (isHan(g[0])) { size_t j = 0; while (j < g.size() && isHan(g[j])) j++; auto s = dec_.segment(g.substr(0, j)); n = s.empty() ? 1 : size_t(std::max(1, m_.wordLen(s[0]))); if (s.size() && s[0] == W_UNK) n = 1; } else n = 1;
          typing_ = false;
          for (size_t i = 0; i < n && i < g.size(); i++) { Key q; q.t = K_LIT; q.ch = g[i]; insertKey(q); }
          update();
        }
        return true;
      }
      int c = cellStartingAt(cur_); typing_ = false; if (c >= 0) cur_ = cells_[size_t(c)].e; else cur_ = int(keys_.size()); if (k.shift) cur_ = int(keys_.size()); update(); return true; }
    case VK_HOME_: typing_ = false; cur_ = 0; update(); return true;
    case VK_END_: typing_ = false; cur_ = int(keys_.size()); update(); return true;
    case VK_DOWN_: { typing_ = false; fromEnd_ = cur_ == int(keys_.size()); update(); int c = fromEnd_ ? cellEndingAt(cur_) : cellStartingAt(cur_); if (c < 0) c = cellEndingAt(cur_); openCandidates(c); refreshView(); return true; }
    case VK_UP_: { typing_ = false; fromEnd_ = true; update(); int c = suspicious(); if (c >= 0) openCandidates(c); refreshView(); return true; }
    case VK_PRIOR_: case VK_NEXT_: return true;
    case VK_SPACE_:
      if (chinese_ && !k.caps && pendingAt(cur_) && typing_) { Key q; q.t = K_END; insertKey(q); typing_ = false; }
      else if (cfg_->autoPunct && chinese_ && !k.caps && !k.shift && cur_ > 0 && cur_ == int(keys_.size()) && keys_.back().aut) { keys_.back().ch = ' '; keys_.back().aut = 0; rev_++; typing_ = false; }      // 再按一次：改回空格
      else if (cfg_->autoPunct && chinese_ && !k.caps && !k.shift && cur_ > 0 && cur_ == int(keys_.size()) && (keys_.back().t != K_LIT || isHan(keys_.back().ch))) { Key q = autoMark(); typing_ = false; insertKey(q); }
      else { Key q; q.t = K_LIT; q.ch = ' '; typing_ = false; insertKey(q); }
      update(); trimLong(commit); return true;
  }
  char16_t c = k.ch;
  if (!chinese_ || k.caps || k.numpad || (k.shift && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))) {
    Key q; q.t = K_LIT; q.ch = c; typing_ = false; insertKey(q); update(); trimLong(commit); return true;
  }
  Key q;
  if (!k.shift && !k.ctrl && layoutKey(cfg_->layout, char(c), &q)) {
    if (q.t == K_TONE) {
      if (pendingAt(cur_) && (typing_ || cur_ == int(keys_.size()))) { insertKey(q); typing_ = false; update(); }
      return true;
    }
    insertKey(q); typing_ = true; update(); trimLong(commit); return true;
  }
  if (c == '`' && !k.ctrl) { typing_ = false; openSymbols(); refreshView(); return true; }
  std::u16string p = punct(c);
  if (!comp) { *commit += p; before_ += p; ctx_ = dec_.contextState(before_); rev_++; refreshView(); return true; }
  Key z; z.t = K_LIT; z.ch = p[0]; typing_ = false; insertKey(z); update(); trimLong(commit); return true;
}

// ---- AI ----
bool Session::makeAiRequest(AiRequest* r) const {
  *r = AiRequest(); r->rev = rev_; r->keys = keys_; r->before = before_;
  if (keys_.empty()) { r->afterCommit = true; return before_.size() >= 4; }
  int han = 0;
  for (const Word& w : path_) {
    int a = w.s;
    if (w.id == -2 || w.ends.size() != w.text.size()) {
      AiRequest::Cell c{w.s, w.e, u'？', false, true, true, w.text}; r->cells.push_back(c); r->text += u'？'; continue;
    }
    for (size_t q = 0; q < w.text.size(); q++) {
      AiRequest::Cell c{a, w.ends[q], w.text[q], keys_[size_t(a)].t == K_LIT, false, false, u"", keys_[size_t(a)].aut != 0};
      if (!c.lit) { bool tone = false; int nsym = 0; const bool reg = Decoder::regular(keys_, a, c.e);
        for (int t = K_INI; t <= (reg ? int(K_FIN) : int(K_INI)); t++) for (int k = a; k < c.e; k++) { const Key& q = keys_[size_t(k)]; if (q.sym() && (!reg || q.t == t)) { c.zy += symChar(q); nsym++; } }
        for (int k = a; k < c.e; k++) if (keys_[size_t(k)].t == K_TONE) { c.zy += symChar(keys_[size_t(k)]); tone = true; }
        c.abbr = nsym == 1 && !tone && keys_[size_t(a)].t == K_INI && keys_[size_t(c.e - 1)].t != K_END; han++; }
      r->cells.push_back(c); r->text += w.text[q]; a = w.ends[q];
    }
  }
  return han >= 2 || (han >= 1 && before_.size() >= 2);
}

bool Session::applyAi(const AiRequest& r, const std::u16string& reply, const std::u16string& next, bool done) {
  if (r.afterCommit) {
    if (!keys_.empty() || r.rev != rev_ || next.empty() || !cfg_->afterCommit) return false;
    idleGhost_ = next; refreshView(); return true;
  }
  if (keys_.empty()) return false;
  // 目前的按鍵必須仍以當時的按鍵為開頭（最後一個音節可以被補完）
  size_t stable = r.keys.empty() ? 0 : r.keys.size() - 1;
  if (keys_.size() < stable) return false;
  for (size_t i = 0; i < stable; i++) if (keys_[i].t != r.keys[i].t || keys_[i].v != r.keys[i].v || (keys_[i].ch != r.keys[i].ch && !(keys_[i].aut && r.keys[i].aut))) return false;
  std::u16string fixed, orig; std::vector<uint8_t> chg; std::vector<std::pair<int, int>> span;
  for (const AiRequest::Cell& c : r.cells) { orig += c.c; span.push_back({c.s, c.e}); }
  size_t diff = 0; bool lenOk = false; const bool may = cfg_->aiCorrect && !noFix_; const std::u16string corrected = sameMarks(r.cells, reply);
  if (corrected == orig) { fixed = orig; lenOk = true; chg.assign(orig.size(), 0); }
  else if (may && !corrected.empty()) {
    // 1) 字數相同：逐字比對讀音（也接受按錯一鍵）
    if (corrected.size() == r.cells.size()) {
      size_t bad = 0, typo = 0; chg.assign(orig.size(), 0);
      for (size_t i = 0; i < r.cells.size(); i++) {
        const AiRequest::Cell& c = r.cells[i]; char16_t a = corrected[i], use = c.c;
        if (c.lit && isMark(a) && isMark(c.c)) use = a;                                     // 標點：下面再決定用誰的
        if (!c.lit && a != c.c) {
          if (isHan(a) && dec_.matchCost(r.keys, c.s, c.e, a, true) < 7.2f && Decoder::regular(r.keys, c.s, c.e)) { use = a; chg[i] = 1; diff++; }
          else if (isHan(a) && cfg_->fixTypos && !numeral(c.c) && dec_.typoCost(r.keys, c.s, c.e, a, cfg_->layout) < 20.f) { use = a; chg[i] = 1; diff++; typo++; }
          else bad++;
        }
        fixed += use;
      }
      lenOk = bad == 0 || !(bad >= diff + 1 && bad * 5 > r.cells.size());          // 讀音對不上的太多＝模型自己改寫了句子，整個放棄
      if (typo > 1 + r.cells.size() / 5) lenOk = false;
      if (bad && lenOk && cfg_->fixTypos) { std::vector<std::pair<int, int>> sp; int ty = 0; if (dec_.align(r.keys, corrected, cfg_->layout, &sp, &ty) && ty <= int(1 + corrected.size() / 5)) { fixed = corrected; span = sp; diff = 1; } }
    } else if (cfg_->fixTypos) {
      // 2) 字數不同（漏按、多按）：整句重新對齊按鍵，對得上才採用
      int ty = 0; if (dec_.align(r.keys, corrected, cfg_->layout, &span, &ty) && ty <= int(1 + corrected.size() / 5)) { fixed = corrected; lenOk = true; diff = 1; }
    }
    if (lenOk) for (size_t i = 0; i < fixed.size(); i++) { const size_t k = size_t(span[i].first); if (k < r.keys.size() && r.keys[k].t == K_LIT && isMark(r.keys[k].ch) && isMark(fixed[i])) fixed[i] = pickMark(r.keys[k].ch, fixed[i], r.keys[k].aut != 0, k + 1 == r.keys.size()); }
    if (lenOk) { chg.assign(fixed.size(), 0); for (size_t i = 0; i < fixed.size(); i++) { chg[i] = isHan(fixed[i]); for (const AiRequest::Cell& c : r.cells) if (c.s == span[i].first && c.e == span[i].second && c.c == fixed[i]) chg[i] = 0; } }
  }
  if (lenOk) for (const AiRequest::Cell& c : r.cells) if (!c.lit && numeral(c.c)) { bool found = false; for (size_t i = 0; i < fixed.size(); i++) if (span[i].first == c.s && span[i].second == c.e) found = fixed[i] == c.c || dec_.matchCost(r.keys, c.s, c.e, fixed[i], true) < 7.2f; if (!found) lenOk = false; }     // 數字不可被改掉
  if (!lenOk) { fixed = orig; chg.assign(orig.size(), 0); diff = 0; span.clear(); for (const AiRequest::Cell& c : r.cells) span.push_back({c.s, c.e}); }
  std::u16string cont = lenOk ? next : u"";
  size_t cut = 0; while (cut < cont.size() && cont[cut] != '\n' && cut < 40) cut++;
  cont = cont.substr(0, cut);
  if (!done && cont.empty() && diff == 0) return false;
  if (plan_.on && plan_.text == fixed + cont) return false;
  for (size_t i = 0; i < fixed.size() && i < span.size(); i++) { const size_t k = size_t(span[i].first); if (k < keys_.size() && k < r.keys.size() && r.keys[k].aut && keys_[k].aut && isMark(fixed[i])) { keys_[k].ch = fixed[i]; keys_[k].aut = 2; } }
  plan_.text = fixed + cont; plan_.changed = chg; plan_.span = span; plan_.keys = r.keys; plan_.base = fixed.size(); plan_.on = true; plan_.ghost = true;
  bool wasOpen = candOpen_;
  if (wasOpen) return false;                          // 選字中不打擾
  update();
  return true;
}
}  // namespace ss
