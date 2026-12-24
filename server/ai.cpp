#include "app.h"
#include "resource.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <set>

struct Gate { std::deque<ULONGLONG> hist; ULONGLONG until = 0; int fails = 0; };   // 每分鐘次數與退避
static Gate gate[3]; static ULONGLONG lastStart = 0, lastNet = 0; static int running = 0; static std::vector<std::thread> workers;
static std::string today(bool month) { time_t t = time(nullptr); struct tm x; localtime_s(&x, &t); char b[16]; strftime(b, sizeof b, month ? "%Y-%m" : "%Y-%m-%d", &x); return b; }

struct Target { ss::AiKind kind; std::string url, model; std::vector<std::string> headers; };
static Target target(const Config& c, ss::AiKind k) {
  Target t; t.kind = k; t.headers = {"Content-Type: application/json"};
  if (k == ss::AI_CLAUDE) { t.model = c.claudeModel; t.url = c.claudeUrl + "/v1/messages"; t.headers.push_back("x-api-key: " + c.claudeKey); t.headers.push_back("anthropic-version: 2023-06-01"); }
  else if (k == ss::AI_GEMINI) { t.model = c.geminiModel; t.url = c.geminiUrl + "/v1beta/models/" + c.geminiModel + ":streamGenerateContent?alt=sse"; t.headers.push_back("x-goog-api-key: " + c.geminiKey); }
  else { t.model = c.localModel; t.url = c.localUrl + "/chat/completions"; }
  return t;
}
static bool usable(int k, bool force) {      // 呼叫者持鎖
  const Config& c = g.cfg; ULONGLONG now = GetTickCount64(); Gate& q = gate[k];
  if (k == 0 && c.claudeKey.empty()) return false;
  if (k == 1 && c.geminiKey.empty()) return false;
  if (k == 2 && (c.localUrl.empty() || c.localModel.empty())) return false;
  if (now < q.until) return false;
  while (!q.hist.empty() && now - q.hist.front() > 60000) q.hist.pop_front();
  if (g.use.month != today(true)) { g.use.month = today(true); g.use.usd = 0; g.use.claudeCalls = 0; g.use.tokIn = g.use.tokOut = 0; }
  if (g.use.day != today(false)) { g.use.day = today(false); g.use.geminiCalls = 0; }
  // 每分鐘次數是我們自己留的餘裕；使用者親自要求的（force）可以用到更接近上限
  if (k == 0 && (g.use.usd >= c.capUsd || int(q.hist.size()) >= c.claudeMin + (force ? c.claudeMin / 6 : 0))) return false;
  if (k == 1 && (g.use.geminiCalls >= c.geminiDay || int(q.hist.size()) >= c.geminiMin + (force ? 2 : 0))) return false;
  return true;
}
static int choose(bool force) {
  switch (g.cfg.engine) { case ENG_AUTO: if (usable(0, force)) return 0; if (usable(1, force)) return 1; return -1; case ENG_CLAUDE: return usable(0, force) ? 0 : -1; case ENG_GEMINI: return usable(1, force) ? 1 : -1; case ENG_LOCAL: return usable(2, force) ? 2 : -1; }
  return -1;
}
// Gemini 今天的次數用完，而且沒有別的引擎可用：明天才會恢復，不是等幾秒就好。呼叫者持鎖
static std::string dayOver() {
  const Config& c = g.cfg; const bool only = c.engine == ENG_GEMINI || (c.engine == ENG_AUTO && !c.geminiKey.empty() && (c.claudeKey.empty() || g.use.usd >= c.capUsd));
  return only && g.use.day == today(false) && g.use.geminiCalls >= c.geminiDay ? "Gemini 今天的 " + std::to_string(c.geminiDay) + " 次已經用完，明天會自動恢復（打字不受影響）" : "";
}
double aiMedian() { std::lock_guard<std::recursive_mutex> l(g.mx); if (g.lat.empty()) return 0; std::vector<double> v(g.lat.begin(), g.lat.end()); std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); return v[v.size() / 2]; }

struct Call { std::shared_ptr<Client> c; ss::AiRequest r; ss::AiStream* st; ULONGLONG lastApply; };
static bool onChunk(void* p, const char* b, size_t n) {
  Call* q = (Call*)p; q->st->feed(b, n);
  std::u16string a, x; bool fd; ss::aiSplit(q->st->text(), q->st->finished(), q->r, &a, &x, &fd);
  std::lock_guard<std::recursive_mutex> l(g.mx);
  if (g.quit) return false;
  if (!q->r.afterCommit && !q->c->s->composing()) return false;      // 已送出，不必再等
  if (fd && q->c->s->applyAi(q->r, a, x, q->st->finished())) { q->c->seq++; publish(q->c); }
  return true;
}

static void worker() {
  while (true) {
    std::shared_ptr<Client> c; ss::AiRequest r; int k = -1; Target t; std::string body; bool warm = false;
    { std::unique_lock<std::recursive_mutex> l(g.mx);
      while (true) {
        if (g.quit) return;
        ULONGLONG now = GetTickCount64(), next = now + 60000; c = g.active.lock();
        if (c && c->aiDue && !c->noAi && aiEnabled()) {
          ULONGLONG due = std::max(c->aiDue, c->aiForce ? 0 : lastStart + ULONGLONG(g.cfg.minGapMs));
          if (now >= due && running < 2) {
            if (!c->aiForce && c->s->rev() == c->aiRev) { c->aiDue = 0; continue; }
            k = choose(c->aiForce);
            if (k >= 0 && c->s->makeAiRequest(&r)) { c->aiRev = c->s->rev(); c->aiCells = c->s->composing() ? c->s->cellCount() : 0; c->aiAsk = now; c->aiDue = 0; c->aiForce = false; c->inflight++; running++; lastStart = now; gate[k].hist.push_back(now); t = target(g.cfg, ss::AiKind(k)); body = ss::aiBody(t.kind, t.model, r, g.cfg.sendBefore, true, g.cfg.s.aiGhost); if (k == 1) g.use.geminiCalls++; break; }
            c->aiDue = 0; c->aiForce = false; c->seq++; continue;
          }
          // 閒置一段時間後第一次打字：先把連線暖起來
          if (running == 0 && now - lastNet > 45000 && c->s->composing()) { k = choose(false); if (k == 0 || k == 1) { warm = true; lastNet = now; t = target(g.cfg, ss::AiKind(k)); running++; break; } }
          next = std::max(due, now + 5);
        }
        g.aiCv.wait_for(l, std::chrono::milliseconds(std::max<ULONGLONG>(1, std::min<ULONGLONG>(next - now, 60000))));
      }
    }
    if (warm) {
      std::string u = k == 0 ? g.cfg.claudeUrl + "/v1/models?limit=1" : g.cfg.geminiUrl + "/v1beta/models?pageSize=1";
      httpGet(u, t.headers, 4000); std::lock_guard<std::recursive_mutex> l(g.mx); running--; lastNet = GetTickCount64(); g.aiCv.notify_all(); continue;
    }
    ss::AiStream st(t.kind); Call q{c, r, &st, 0};
    HttpResult h = httpPost(t.url, t.headers, body, onChunk, &q, 7000);
    { std::lock_guard<std::recursive_mutex> l(g.mx);
      running--; c->inflight--; lastNet = GetTickCount64(); Gate& G = gate[k];
      if (h.status == 200 && st.error().empty() && h.err.empty()) {
        G.fails = 0; g.lat.push_back(h.total); if (g.lat.size() > 30) g.lat.pop_front(); g.lastErr.clear(); g.lastEngine = k == 0 ? "Claude" : k == 1 ? "Gemini" : "本機模型";
        if (h.rpm > 0 && k == 0) g.cfg.claudeMin = std::max(5, int(h.rpm * 0.85));     // 依實際回傳的上限調整步調
        std::u16string a, x; bool fd; ss::aiSplit(st.text(), true, r, &a, &x, &fd); if (c->s->applyAi(r, a, x, true)) c->seq++;
      } else if (h.err.empty() || h.status) {
        G.fails++; std::string m = !st.error().empty() ? st.error() : "HTTP " + std::to_string(h.status) + "：" + ss::aiErrorMessage(h.body);
        ULONGLONG w = h.status == 429 ? ULONGLONG(std::max(8L, h.retryAfter)) * 1000 : h.status == 401 || h.status == 403 || h.status == 400 || h.status == 404 ? 300000 : std::min(60000, 3000 << std::min(4, G.fails));
        G.until = GetTickCount64() + w; g.lastErr = m; g.lastErrAt = GetTickCount64();
      } else { G.fails++; if (G.fails >= 2) G.until = GetTickCount64() + ULONGLONG(std::min(60000, 3000 << std::min(4, G.fails))); g.lastErr = h.err; g.lastErrAt = GetTickCount64(); }
      long in = st.usage.in ? st.usage.in : (h.status == 200 ? long(body.size() / 3) : 0), out = std::max(st.usage.out, long(st.text().size() / 3));
      if (k == 0 && h.status == 200) { g.use.claudeCalls++; g.use.tokIn += in; g.use.tokOut += out; g.use.usd += in * g.cfg.priceIn / 1e6 + out * g.cfg.priceOut / 1e6; }
      c->seq++; publish(c);
      if (c->s->composing() && c->s->rev() != c->aiRev && !c->aiDue && !c->s->view().candOpen && !c->s->planAlive()) c->aiDue = GetTickCount64() + ULONGLONG(g.cfg.delayMs) / 2;
      g.aiCv.notify_all();
    }
  }
}
void aiStart() { for (int i = 0; i < 2; i++) workers.emplace_back(worker); }
void aiStop() { { std::lock_guard<std::recursive_mutex> l(g.mx); g.quit = true; } g.aiCv.notify_all(); for (auto& t : workers) t.detach(); workers.clear(); }
void aiKick() { g.aiCv.notify_all(); }
void aiReset() { std::lock_guard<std::recursive_mutex> l(g.mx); for (Gate& q : gate) { q.until = 0; q.fails = 0; } g.lastErr.clear(); g.lat.clear(); lastNet = 0; }

std::wstring aiStatus() {
  std::lock_guard<std::recursive_mutex> l(g.mx); wchar_t b[256];
  if (!aiEnabled()) return L"AI：未啟用（離線選字）";
  if (!dayOver().empty()) return L"AI：" + A2W(dayOver());
  if (g.use.usd >= g.cfg.capUsd && g.cfg.engine != ENG_GEMINI && g.cfg.engine != ENG_LOCAL && (g.cfg.engine == ENG_CLAUDE || !g.cfg.claudeKey.empty())) { swprintf(b, 256, L"AI：Claude 已達本月上限 $%.2f", g.cfg.capUsd); return b; }
  if (!g.lastErr.empty()) return L"AI 錯誤：" + A2W(g.lastErr).substr(0, 90);
  double m = aiMedian();
  if (m > 0) swprintf(b, 256, L"AI：%ls　回應中位數 %.2f 秒　本月 $%.3f", A2W(g.lastEngine).c_str(), m, g.use.usd); else swprintf(b, 256, L"AI：已啟用　本月 $%.3f", g.use.usd);
  return b;
}

static bool pingChunk(void* p, const char* b, size_t n) { ((ss::AiStream*)p)->feed(b, n); return true; }
std::string aiSpeedTest(const Config& c, std::atomic<bool>* cancel) {
  std::string out; bool any = false;
  for (int k = 0; k < 3; k++) {
    if ((k == 0 && c.claudeKey.empty()) || (k == 1 && c.geminiKey.empty()) || (k == 2 && (c.localUrl.empty() || c.localModel.empty()))) continue;
    any = true; Target t = target(c, ss::AiKind(k)); std::string name = std::string(k == 0 ? "Claude " : k == 1 ? "Gemini " : "本機 ") + t.model; std::vector<double> a, b; std::string err, sample; int N = k == 1 ? 3 : 5;
    for (int i = 0; i < N + 1 && !*cancel; i++) {          // 第一次含連線建立，不列入
      ss::AiStream st(t.kind); HttpResult h = httpPost(t.url, t.headers, ss::aiPingBody(t.kind, t.model), pingChunk, &st, 15000);
      if (h.status != 200 || !st.error().empty()) { err = !h.err.empty() ? h.err : !st.error().empty() ? st.error() : "HTTP " + std::to_string(h.status) + "：" + ss::aiErrorMessage(h.body); break; }
      if (i) { a.push_back(h.ttft); b.push_back(h.total); } sample = st.text();
      if (k == 0) { std::lock_guard<std::recursive_mutex> l(g.mx); g.use.usd += st.usage.in * c.priceIn / 1e6 + st.usage.out * c.priceOut / 1e6; } if (k == 1) { std::lock_guard<std::recursive_mutex> l(g.mx); g.use.geminiCalls++; }
    }
    if (!err.empty()) { out += name + "\n　失敗：" + err + "\n"; continue; }
    if (b.empty()) continue;
    std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end()); char z[200]; snprintf(z, sizeof z, "\n　首字 %.2f 秒，完成 %.2f 秒（%d 次中位數）\n", a[a.size() / 2], b[b.size() / 2], int(b.size())); for (auto& ch : sample) if (ch == '\n') ch = ' '; out += name + z + "　測試句回覆：" + sample + "\n";
  }
  return any ? out : "還沒有填入任何金鑰。";
}

// 英文拼字與文法：和中文校正共用金鑰、次數與花費限制
bool aiReady(std::string* why) {
  const Config& c = g.cfg; std::string w;
  if (c.engine == ENG_OFF) w = "AI 目前是關閉的。請到「設定」選擇引擎，才能修英文";
  else if (c.engine == ENG_LOCAL ? c.localUrl.empty() || c.localModel.empty() : c.engine == ENG_CLAUDE ? c.claudeKey.empty() : c.engine == ENG_GEMINI ? c.geminiKey.empty() : c.claudeKey.empty() && c.geminiKey.empty()) w = "要先在「設定」填入 AI 金鑰，才能修英文";
  if (why) *why = w;
  return w.empty();
}
static const ss::EnWords& dict() {              // 內嵌的英文字典
  static ss::EnWords w; static std::once_flag f;
  std::call_once(f, [] { HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_ENWORDS), MAKEINTRESOURCEW(10)); HGLOBAL h = r ? LoadResource(nullptr, r) : nullptr; if (h) w.open(LockResource(h), SizeofResource(nullptr, r)); });
  return w;
}
static bool enCall(int k, const Target& t, const std::string& body, std::string* text, std::string* err) {
  ss::AiStream st(t.kind); HttpResult h = httpPost(t.url, t.headers, body, pingChunk, &st, 20000);
  std::lock_guard<std::recursive_mutex> l(g.mx); lastNet = GetTickCount64();
  long in = st.usage.in ? st.usage.in : (h.status == 200 ? long(body.size() / 3) : 0), out = std::max(st.usage.out, long(st.text().size() / 3));
  if (k == 0 && h.status == 200) { g.use.claudeCalls++; g.use.tokIn += in; g.use.tokOut += out; g.use.usd += in * g.cfg.priceIn / 1e6 + out * g.cfg.priceOut / 1e6; }
  if (h.status != 200 || !st.error().empty() || !h.err.empty()) { *err = !st.error().empty() ? st.error() : h.status && h.status != 200 ? "HTTP " + std::to_string(h.status) + "：" + ss::aiErrorMessage(h.body) : "連不上 AI，請檢查網路後再試一次（" + h.err + "）"; return false; }
  *text = st.text(); return true;
}
bool aiEnglish(const std::u16string& text, std::u16string* fixed, std::u16string* zh, std::vector<std::string>* odd, std::string* err) {
  int k; Target t; const ss::EnText e = ss::enText(text, &dict()); std::string first, second;
  auto book = [&] { gate[k].hist.push_back(GetTickCount64()); if (k == 1) g.use.geminiCalls++; };
  { std::lock_guard<std::recursive_mutex> l(g.mx); if (!aiReady(err)) return false;
    k = choose(true); if (k < 0) { *err = !dayOver().empty() ? dayOver() : g.cfg.engine != ENG_GEMINI && g.cfg.engine != ENG_LOCAL && g.use.usd >= g.cfg.capUsd ? "AI 已到本月花費上限，可以到「設定」調整" : !g.lastErr.empty() ? "AI 暫時不能用：" + g.lastErr : "AI 忙線中，請過幾秒再試"; return false; }
    book(); t = target(g.cfg, ss::AiKind(k)); }
  if (!enCall(k, t, ss::enBody(t.kind, t.model, e), &first, err) || !ss::enParse(first, e, fixed, zh, err)) return false;
  // 還留著字典裡沒有的字：指給它看，請它再看一次。它看過兩次仍保留的（名稱、術語），之後就不再為了它多問
  static std::set<std::string> kept;                         // 由 g.mx 保護
  auto left = [&](const std::u16string& s) { std::vector<std::string> v; for (auto& w : dict().odd(s)) if (std::find(e.odd.begin(), e.odd.end(), w) != e.odd.end()) v.push_back(w); return v; };
  const std::vector<std::string> l1 = left(*fixed); bool ask = false;
  if (!l1.empty()) { std::lock_guard<std::recursive_mutex> l(g.mx); ask = *fixed == text; for (auto& w : l1) ask = ask || !kept.count(w); ask = ask && !g.quit && usable(k, true); if (ask) book(); }
  std::u16string f2, z2; std::string e2;
  if (ask && enCall(k, t, ss::enAgain(t.kind, t.model, e, first, l1), &second, &e2) && ss::enParse(second + "\n" + first, e, &f2, &z2, &e2)) { *fixed = f2; *zh = z2; std::lock_guard<std::recursive_mutex> l(g.mx); for (auto& w : left(f2)) kept.insert(w); }
  if (*fixed == text) for (auto& w : left(text)) if (w != "i" && w.compare(0, 2, "i'")) odd->push_back(w);
  return true;
}
