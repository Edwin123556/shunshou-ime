#include "app.h"
#include <sddl.h>
#include <algorithm>
#include <cwctype>

static HANDLE gAccept = nullptr; static std::wstring gName; static SECURITY_ATTRIBUTES gSa; static PSECURITY_DESCRIPTOR gSd = nullptr;

bool aiEnabled() {
  const Config& c = g.cfg;
  if (!c.s.aiCorrect && !c.s.aiGhost) return false;
  switch (c.engine) { case ENG_AUTO: return !c.claudeKey.empty() || !c.geminiKey.empty(); case ENG_CLAUDE: return !c.claudeKey.empty(); case ENG_GEMINI: return !c.geminiKey.empty(); case ENG_LOCAL: return !c.localUrl.empty() && !c.localModel.empty(); }
  return false;
}

std::shared_ptr<Client> newClient(const std::wstring& exe, bool local) {
  auto c = std::make_shared<Client>(); c->local = local; c->exe = exe;
  std::lock_guard<std::recursive_mutex> l(g.mx);
  c->s.reset(new ss::Session(*g.model, g.user.get(), &g.cfg.s));
  std::wstring list = L";" + A2W(g.cfg.blockApps) + L";", e = L";" + exe + L";";
  for (auto& ch : list) ch = wchar_t(towlower(ch));
  for (auto& ch : e) ch = wchar_t(towlower(ch));
  c->noAi = !exe.empty() && list.find(e) != std::wstring::npos;
  g.clients.push_back(c); return c;
}
void dropClient(const std::shared_ptr<Client>& c) {
  std::lock_guard<std::recursive_mutex> l(g.mx);
  if (g.active.lock() == c) { g.active.reset(); g.ui = UiState(); PostMessageW(g.main, WM_APP_UI, 0, 0); }
  g.clients.erase(std::remove(g.clients.begin(), g.clients.end(), c), g.clients.end());
}

void publish(const std::shared_ptr<Client>& c) {        // 呼叫者需持有 g.mx
  if (g.active.lock() != c) return;
  UiState u; u.v = c->s->view(); u.caret = c->caret; u.caretOk = c->caretState == 1; u.local = c->local; u.modeTip = c->modeTip;
  c->uiWait = 0;
  u.visible = c->focused && c->caretState != 0 && (c->s->composing() || u.v.candOpen || !u.v.ghost.empty() || c->modeTip != 0);
  u.idle = !c->s->composing();
  g.ui = u; PostMessageW(g.main, WM_APP_UI, 0, 0);
}
// 滑鼠在選字窗或符號表上點選（畫面執行緒呼叫，需持有 g.mx）
void clientPick(const std::shared_ptr<Client>& c, int i, bool keep) {
  std::u16string t; if (!c->s->selectCandidate(i, &t, keep)) return;
  if (c->local) tryoutInsert(U2W(t)); else c->pend += t;
  c->seq++; publish(c);
}

static void scheduleAi(const std::shared_ptr<Client>& c, bool committed) {
  if (!aiEnabled() || c->noAi || c->priv) { c->aiDue = 0; return; }
  bool want = c->s->composing() ? !c->s->view().candOpen : (committed && g.cfg.s.afterCommit);
  if (!want || (c->s->composing() && c->s->planAlive())) { c->aiDue = 0; return; }
  const ULONGLONG now = GetTickCount64(); c->aiDue = now + ULONGLONG(c->s->composing() ? g.cfg.delayMs : std::max(400, g.cfg.delayMs));
  // 連續打字不停頓時：多打了幾個字、而且本機沒把握，就先問，不必等停下來
  if (c->s->composing()) { const int n = c->s->cellCount(); if (n < c->aiCells) c->aiCells = n; if (n >= c->aiCells + (c->s->midSyllable() ? 6 : 4) && now - c->aiAsk > 1000 && c->s->doubtful()) c->aiDue = now; }
  aiKick();
}

// 詞庫預讀：啟動時，以及閒置一陣子後又回來打字時（Windows 可能已把它移出記憶體）
static std::atomic<bool> gWarming{false}; static ULONGLONG gLast = 0;
static DWORD WINAPI warmRun(void*) { g.model->warm(); gWarming = false; return 0; }
void touchModel() {                              // 啟動時呼叫一次；之後的呼叫者需持有 g.mx
  const ULONGLONG now = GetTickCount64(); const bool idle = !gLast || now - gLast > 180000; gLast = now;
  if (!idle || gWarming.exchange(true)) return;
  HANDLE t = CreateThread(nullptr, 0, warmRun, nullptr, 0, nullptr); if (t) CloseHandle(t); else gWarming = false;
}

static void logRecent(const std::shared_ptr<Client>& c) { std::string s = c->s->takeLog(); if (s.empty() || c->priv || c->noAi) return; g.recent.push_back(s); while (g.recent.size() > 10) g.recent.pop_front(); }

Reply clientKey(const std::shared_ptr<Client>& c, const ss::KeyInput& k) {
  Reply r; std::lock_guard<std::recursive_mutex> l(g.mx);
  g.active = c; c->focused = true; c->modeTip = 0; touchModel();
  if (enComposing(c, k)) { r.eaten = true; c->seq++; if (c->local) publish(c); else { c->uiWait = GetTickCount64(); PostMessageW(g.main, WM_APP_WAIT, 0, 0); } return r; }      // 英文修正的預覽
  const bool was = c->s->composing(), panelWas = c->s->view().candOpen;
  bool noGhost = c->s->composing() && c->s->view().ghost.empty() && !c->s->view().candOpen;
  r.eaten = c->s->onKey(k, &r.commit);
  c->seq++;
  scheduleAi(c, !r.commit.empty());
  if (k.vk == VK_SPACE && c->aiDue && c->s->atBreak()) { c->aiDue = GetTickCount64(); aiKick(); }          // 空白＝這句打完了：不等停頓，馬上檢查整句（一聲的空白不算）
  logRecent(c);
  if (k.vk == VK_TAB && noGhost && c->s->composing() && aiEnabled() && !c->noAi && !c->priv) { c->aiForce = true; c->aiDue = GetTickCount64(); aiKick(); }   // 手動要求預測
  if (!was) c->aiCells = 0;
  if (!was && c->s->composing() && !c->local) c->caretState = 0;      // 新的組字：等拿到位置再顯示，避免閃在舊位置
  const bool panel = c->s->view().candOpen;
  if (!was && !panelWas && panel && !c->s->composing() && !c->local) c->caretState = 0;      // 沒在組字時打開符號表：同樣等位置
  if (c->local || (!c->s->composing() && c->s->view().ghost.empty() && !panel)) publish(c);
  else { c->uiWait = GetTickCount64(); PostMessageW(g.main, WM_APP_WAIT, 0, 0); }        // 等 SC_CARET 一起更新
  return r;
}
void clientToggle(const std::shared_ptr<Client>& c, std::u16string* commit) {
  std::lock_guard<std::recursive_mutex> l(g.mx); g.active = c; c->focused = true; c->s->toggleMode(commit); c->seq++; c->modeTip = GetTickCount64(); if (c->local) publish(c); else { c->uiWait = GetTickCount64(); PostMessageW(g.main, WM_APP_WAIT, 0, 0); }
}
void clientFocus(const std::shared_ptr<Client>& c, bool in) {
  std::lock_guard<std::recursive_mutex> l(g.mx); c->focused = in; c->pend.clear(); if (!c->s->composing()) c->s->closePanel();
  if (in) { touchModel(); g.active = c; c->caretState = 0; publish(c); }
  else { c->aiDue = 0; c->modeTip = 0; c->s->dropGhost(); if (g.active.lock() == c) { g.ui = UiState(); PostMessageW(g.main, WM_APP_UI, 0, 0); } }
}
void clientCaret(const std::shared_ptr<Client>& c, const RECT& r, bool ok) {
  std::lock_guard<std::recursive_mutex> l(g.mx); c->caret = r; c->caretState = ok ? 1 : 2; publish(c);
}

static bool answer(HANDLE h, const std::shared_ptr<Client>& c, bool eaten, const std::u16string& commit, bool withView, bool changed) {
  static thread_local std::vector<uint8_t> buf(SS_BUFSIZE);
  SsResp* p = (SsResp*)buf.data(); memset(p, 0, sizeof *p); p->magic = SS_MAGIC; p->ver = SS_VER;
  uint8_t* o = buf.data() + sizeof(SsResp);
  { std::lock_guard<std::recursive_mutex> l(g.mx);
    const ss::View& v = c->s->view();
    p->flags = uint16_t((eaten ? RF_EATEN : 0) | (c->s->chinese() ? RF_CHINESE : 0) | (c->s->composing() ? RF_COMPOSING : 0) | (changed ? RF_CHANGED : 0) | (v.candOpen ? RF_PANEL : 0) | ((v.candOpen || (c->s->composing() && (c->aiDue || c->inflight > 0 || enActive(c)))) ? RF_POLL : 0));
    p->seq = c->seq; p->caret = v.caret;
    size_t n = std::min(commit.size(), size_t(SS_MAXTEXT)); p->commitLen = uint32_t(n); memcpy(o, commit.data(), n * 2); o += n * 2;
    if (withView) { size_t m = std::min(v.preedit.size(), size_t(SS_MAXTEXT)); p->preLen = uint32_t(m); memcpy(o, v.preedit.data(), m * 2); o += m * 2; memcpy(o, v.attr.data(), m); o += m; c->sentSeq = c->seq; }
  }
  DWORD w; return WriteFile(h, buf.data(), DWORD(o - buf.data()), &w, nullptr) != 0;
}

static ss::KeyInput keyOf(const SsReq& r) {
  ss::KeyInput k; k.vk = int(r.a); k.ch = char16_t(r.b); k.shift = r.c & KF_SHIFT; k.ctrl = r.c & KF_CTRL; k.alt = r.c & KF_ALT; k.caps = r.c & KF_CAPS; k.numpad = r.c & KF_NUMPAD; return k;
}

static DWORD WINAPI serve(void* arg) {
  HANDLE h = HANDLE(arg);
  std::wstring exe; ULONG pid = 0;
  if (GetNamedPipeClientProcessId(h, &pid)) { HANDLE pr = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (pr) { wchar_t b[1024]; DWORD n = 1024; if (QueryFullProcessImageNameW(pr, 0, b, &n)) { exe = b; exe = exe.substr(exe.rfind(L'\\') + 1); } CloseHandle(pr); } }
  auto c = newClient(exe, false);
  std::vector<uint8_t> buf(sizeof(SsReq) + SS_MAXTEXT * 2 + 16);
  while (!g.quit) {
    DWORD n = 0;
    if (!ReadFile(h, buf.data(), DWORD(buf.size()), &n, nullptr)) break;
    if (n < sizeof(SsReq)) break;
    SsReq r; memcpy(&r, buf.data(), sizeof r);
    if (r.magic != SS_MAGIC || r.ver != SS_VER || r.textLen > SS_MAXTEXT || n < sizeof(SsReq) + r.textLen * 2) break;
    bool ok = true;
    switch (r.cmd) {
      case SC_TEST: { bool e; { std::lock_guard<std::recursive_mutex> l(g.mx); e = c->s->wouldEat(keyOf(r)); } ok = answer(h, c, e, u"", false, false); break; }
      case SC_KEY: { std::u16string t; { std::lock_guard<std::recursive_mutex> l(g.mx); t.swap(c->pend); } Reply p = clientKey(c, keyOf(r)); p.commit = t + p.commit; ok = answer(h, c, p.eaten, p.commit, true, true); break; }
      case SC_TOGGLE: { std::u16string t; clientToggle(c, &t); ok = answer(h, c, true, t, true, true); break; }
      case SC_FOCUS: clientFocus(c, r.a != 0); ok = answer(h, c, false, u"", true, false); break;
      case SC_CARET: { RECT q{r.rc[0], r.rc[1], r.rc[2], r.rc[3]}; clientCaret(c, q, r.a != 0); ok = answer(h, c, false, u"", false, false); break; }
      case SC_BEFORE: { std::u16string t((const char16_t*)(buf.data() + sizeof(SsReq)), r.textLen); { std::lock_guard<std::recursive_mutex> l(g.mx); c->s->setBefore(t); c->priv = (r.a & 1) != 0; } ok = answer(h, c, false, u"", false, false); break; }
      case SC_POLL: { bool ch; std::u16string t; { std::lock_guard<std::recursive_mutex> l(g.mx); ch = c->seq != c->sentSeq; if (ch) t.swap(c->pend); } ok = answer(h, c, false, t, ch, ch); break; }
      case SC_FLUSH: { std::u16string t; { std::lock_guard<std::recursive_mutex> l(g.mx); c->s->flush(&t); logRecent(c); c->seq++; c->aiDue = 0; publish(c); } ok = answer(h, c, true, t, true, true); break; }
      case SC_TERMINATED: { std::u16string t; { std::lock_guard<std::recursive_mutex> l(g.mx); c->s->flush(&t); logRecent(c); c->seq++; c->aiDue = 0; publish(c); } ok = answer(h, c, false, u"", true, true); break; }
      case SC_HIDE: { { std::lock_guard<std::recursive_mutex> l(g.mx); c->s->dropGhost(); publish(c); } ok = answer(h, c, false, u"", false, false); break; }
      default: ok = answer(h, c, false, u"", false, false);
    }
    if (!ok) break;
  }
  dropClient(c);
  FlushFileBuffers(h); DisconnectNamedPipe(h); CloseHandle(h); return 0;
}

static HANDLE makePipe(bool first) {
  return CreateNamedPipeW(gName.c_str(), PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, 16384, 8192, 0, gSd ? &gSa : nullptr);
}
static DWORD WINAPI acceptLoop(void*) {
  HANDLE h = makePipe(true);
  while (!g.quit) {
    if (h == INVALID_HANDLE_VALUE) { Sleep(300); h = makePipe(false); continue; }
    BOOL ok = ConnectNamedPipe(h, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
    if (g.quit) { CloseHandle(h); break; }
    if (ok) { HANDLE t = CreateThread(nullptr, 0, serve, h, 0, nullptr); if (t) CloseHandle(t); else CloseHandle(h); } else CloseHandle(h);
    h = makePipe(false);
  }
  return 0;
}
static std::wstring userSid() {
  HANDLE t; std::wstring s; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return s;
  BYTE b[256]; DWORD n = sizeof b; if (GetTokenInformation(t, TokenUser, b, n, &n)) { LPWSTR w; if (ConvertSidToStringSidW(((TOKEN_USER*)b)->User.Sid, &w)) { s = w; LocalFree(w); } } CloseHandle(t); return s;
}
void ipcStart() {
  DWORD ss = 0; ProcessIdToSessionId(GetCurrentProcessId(), &ss); wchar_t b[128]; swprintf(b, 128, SS_PIPE_FMT, ss); gName = b;
  std::wstring sid = userSid();       // 只允許本人、系統，以及本人的市集應用程式（沙箱）
  std::wstring base = L"D:P(A;;GA;;;SY)(A;;GA;;;" + (sid.empty() ? std::wstring(L"IU") : sid) + L")";
  std::wstring full = base + L"(A;;0x12019f;;;AC)(A;;0x12019f;;;S-1-15-2-2)S:(ML;;NW;;;LW)";
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(full.c_str(), SDDL_REVISION_1, &gSd, nullptr)) ConvertStringSecurityDescriptorToSecurityDescriptorW(base.c_str(), SDDL_REVISION_1, &gSd, nullptr);
  gSa.nLength = sizeof gSa; gSa.lpSecurityDescriptor = gSd; gSa.bInheritHandle = FALSE;
  gAccept = CreateThread(nullptr, 0, acceptLoop, nullptr, 0, nullptr);
}
void ipcStop() { g.quit = true; HANDLE h = CreateFileW(gName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); if (h != INVALID_HANDLE_VALUE) CloseHandle(h); if (gAccept) WaitForSingleObject(gAccept, 1000); }
