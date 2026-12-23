// 英文修正：快捷鍵 → 讀取選取的文字（沒選取＝游標前面這一段）→ AI → 預覽 → Tab 採用／Esc 不要
// 使用者採用之前，原文一個字都不會動；採用時會再核對一次內容，不一樣就不改。
// 全部在背景程式完成：不需要換掉輸入法元件，也不監看鍵盤（只在預覽時借用 Tab、Enter、Esc 三個快捷鍵）
#include "app.h"
#include <oleacc.h>
#include <algorithm>
#include <cstdlib>
#include <cwctype>

const wchar_t* EN_KEYS[4] = {L"Ctrl + Alt + E", L"Ctrl + Alt + G", L"Ctrl + Alt + F", L"不使用"};

enum Phase { P_NONE, P_WORK, P_ASK, P_APPLY, P_MSG };
enum Src { S_APP, S_COMP, S_TRY };                 // 其他程式、組字中、試打視窗
struct Job {
  Phase phase = P_NONE; Src src = S_APP; uint32_t id = 0; ULONGLONG until = 0;
  HWND win = nullptr; bool line = false; int ups = 0, skip = 0;                // line＝使用者沒有選取，由我們往前找到這一段：往上幾行、再退掉前面幾個字
  std::shared_ptr<Client> c; ss::Session::EnParts parts;
  std::u16string orig, fixed, zh; ss::EnDiff diff; std::string msg;
  RECT at{}; bool atOk = false, based = false, armed = false; LONG baseX = 0;  // 顯示位置；預覽開始時的游標位置
  int hold = 0; ULONGLONG holdEnd = 0;             // 剛按下的那個鍵，放開之前不再理會（免得連發）
  std::string pre;                                 // 一開始就知道不能做的原因
  ULONGLONG since = 0; bool slow = false;          // 套用開始的時間；超過一下子就顯示「套用中」
};
static Job E;                                      // 以 g.mx 保護
static std::atomic<bool> gBusy{false};             // 正在操作鍵盤與剪貼簿；一次只做一件
static std::atomic<int> gQueue{0};                 // 有幾件在等
static bool enter() { gQueue++; bool ok = false; for (int i = 0; i < 400 && !ok && !g.quit; i++) { ok = !gBusy.exchange(true); if (!ok) Sleep(12); } gQueue--; return ok; }
enum { HK_EN = 1, HK_TAB, HK_ENTER, HK_ESC };

static void holdKey(int vk) { E.hold = vk; E.holdEnd = GetTickCount64() + 3000; }
static void poke() { PostMessageW(g.main, WM_APP_EN, 0, 0); }
static bool alive(uint32_t id) { std::lock_guard<std::recursive_mutex> l(g.mx); return !g.quit && E.id == id && (E.phase == P_WORK || E.phase == P_APPLY); }
static void shut() { E.phase = P_NONE; E.id++; E.c.reset(); }                 // 呼叫者持鎖
static void rest(uint32_t id) { { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id == id && E.phase == P_APPLY) E.phase = P_NONE; } poke(); }      // 已經改好了：先把 Tab、Enter 還給使用者
static void say(uint32_t id, const std::string& m, const std::u16string& zh = u"", int ms = 5000) {
  { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id != id) return; E.phase = P_MSG; E.msg = m; E.zh = zh; E.until = GetTickCount64() + ULONGLONG(ms); } poke();
}

// ---------------- 鍵盤 ----------------
struct Keys {
  std::vector<INPUT> v;
  void one(WORD vk, bool up) {
    const bool ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN;
    INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = vk; i.ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)); i.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (ext ? KEYEVENTF_EXTENDEDKEY : 0); v.push_back(i);
  }
  Keys& down(WORD vk) { one(vk, false); return *this; }
  Keys& up(WORD vk) { one(vk, true); return *this; }
  Keys& tap(WORD vk, int n = 1) { while (n-- > 0) { one(vk, false); one(vk, true); } return *this; }
  Keys& shift(WORD vk, int n = 1) { return n > 0 ? down(VK_SHIFT).tap(vk, n).up(VK_SHIFT) : *this; }
  void send() { if (!v.empty()) SendInput(UINT(v.size()), v.data(), sizeof(INPUT)); v.clear(); }
};
static bool held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static void letGo() {                              // 等使用者放開快捷鍵，免得 Ctrl／Alt 混進接下來的按鍵
  static const int K[] = {VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LSHIFT, VK_RSHIFT, VK_LWIN, VK_RWIN};
  const ULONGLONG t0 = GetTickCount64(); bool first = true;
  while (true) {
    bool any = false; for (int k : K) any = any || held(k);
    if (!any) break;
    if (first) { Keys().tap(0xE8).send(); first = false; }      // 沒有作用的鍵：放開 Alt 時才不會叫出選單
    if (GetTickCount64() - t0 > 1500) { Keys u; for (int k : K) if (held(k)) u.up(WORD(k)); u.send(); break; }
    Sleep(8);
  }
  Sleep(15);
}

// ---------------- 目標程式 ----------------
static bool startsWith(const std::wstring& s, const wchar_t* p) { return s.compare(0, wcslen(p), p) == 0; }
struct Where { std::wstring cls, exe; HWND edit = nullptr; bool jump = false, noLine = false, secret = false; };
// 標準編輯框（記事本、對話框等）可以直接問選取範圍；問不到、游標在最前面或太後面時回傳 false
static bool editSel(HWND e, DWORD* a, DWORD* b) { DWORD_PTR q = 0; if (!SendMessageTimeoutW(e, EM_GETSEL, 0, 0, SMTO_ABORTIFHUNG, 500, &q) || DWORD(q) == DWORD(-1) || !HIWORD(q)) return false; *a = LOWORD(q); *b = HIWORD(q); return *b >= *a; }
static bool setSel(HWND e, DWORD a, DWORD b) { DWORD_PTR q; return SendMessageTimeoutW(e, EM_SETSEL, a, LPARAM(b), SMTO_ABORTIFHUNG, 500, &q) != 0; }
static std::wstring exeName(HWND w) {
  std::wstring r; wchar_t b[1024]; DWORD pid = 0, n = 1024; GetWindowThreadProcessId(w, &pid); HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return r;
  if (QueryFullProcessImageNameW(p, 0, b, &n)) { r = b; r = r.substr(r.rfind(L'\\') + 1); for (auto& c : r) c = wchar_t(towlower(c)); }
  CloseHandle(p); return r;
}
static Where whereIs(HWND w) {
  Where r; wchar_t b[1024]; if (GetClassNameW(w, b, 1024)) r.cls = b;
  r.exe = exeName(w);
  GUITHREADINFO gi{}; gi.cbSize = sizeof gi; DWORD_PTR q = 0; HWND f = GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &gi) ? gi.hwndFocus : nullptr;
  if (f && GetClassNameW(f, b, 1024)) {
    std::wstring c = b; for (auto& x : c) x = wchar_t(towlower(x)); const bool ed = c.find(L"edit") != std::wstring::npos; DWORD x, y;
    r.secret = (ed && (GetWindowLongW(f, GWL_STYLE) & ES_PASSWORD)) || (SendMessageTimeoutW(f, EM_GETPASSWORDCHAR, 0, 0, SMTO_ABORTIFHUNG, 300, &q) && q);      // 密碼欄：絕不讀取
    if (ed && !r.secret && editSel(f, &x, &y)) r.edit = f;
  }
  // 瀏覽器（含內嵌在 Teams、新版 Outlook 裡的）、Word、Outlook：一定認得 Ctrl+Insert；有選取時按 → 會回到選取結尾
  auto known = [](const std::wstring& c) { for (auto* s : {L"Chrome_", L"MozillaWindowClass", L"OpusApp", L"rctrl_renwnd32", L"_WwG"}) if (startsWith(c, s)) return true; return false; };
  r.jump = known(r.cls); for (int i = 0; f && !r.jump && i < 12; i++, f = GetParent(f)) if (GetClassNameW(f, b, 1024)) r.jump = known(b);
  // 試算表、終端機、遠端桌面、檔案總管：按方向鍵會換格、送到另一端或選到檔案，不自動往前選，要使用者自己選取
  for (auto* s : {L"XLMAIN", L"ConsoleWindowClass", L"CASCADIA_HOSTING_WINDOW_CLASS", L"PuTTY", L"KiTTY", L"mintty", L"VirtualConsoleClass", L"VTWin32", L"TscShellContainerClass", L"CabinetWClass", L"Progman", L"WorkerW", L"Shell_TrayWnd"}) r.noLine = r.noLine || r.cls == s;
  for (auto* s : {L"excel.exe", L"et.exe", L"ttermpro.exe", L"xshell.exe", L"securecrt.exe", L"mobaxterm.exe", L"wezterm-gui.exe", L"alacritty.exe", L"tabby.exe", L"hyper.exe", L"rustdesk.exe", L"anydesk.exe", L"teamviewer.exe", L"vncviewer.exe"}) r.noLine = r.noLine || r.exe == s;
  return r;
}

// ---------------- 剪貼簿 ----------------
static bool openClip(int ms = 600) { const ULONGLONG t0 = GetTickCount64(); while (!OpenClipboard(g.main)) { if (GetTickCount64() - t0 > ULONGLONG(ms)) return false; Sleep(8); } return true; }
struct Clip { std::vector<std::pair<UINT, std::vector<BYTE>>> d; bool ok = false; };
static bool skipFormat(UINT f) {
  if (f == CF_BITMAP || f == CF_METAFILEPICT || f == CF_PALETTE || f == CF_TEXT || f == CF_OEMTEXT || (f >= CF_OWNERDISPLAY && f < 0xC000)) return true;      // 由其他格式代表，或不是一般記憶體
  if (f < 0xC000) return false;
  wchar_t n[128]; if (!GetClipboardFormatNameW(f, n, 128)) return false;
  for (auto* s : {L"DataObject", L"Ole Private Data", L"Embed Source", L"Embedded Object", L"Object Descriptor", L"Link Source", L"Link Source Descriptor", L"ObjectLink", L"OwnerLink", L"Native"}) if (!_wcsicmp(n, s)) return true;
  return false;
}
static Clip saveClip() {
  Clip c; if (!openClip()) return c;
  size_t tot = 0; const ULONGLONG t0 = GetTickCount64();
  for (UINT f = EnumClipboardFormats(0); f; f = EnumClipboardFormats(f)) {
    if (GetTickCount64() - t0 > 1500) break;
    if (skipFormat(f) || ((f == CF_DIB || f == CF_DIBV5) && std::any_of(c.d.begin(), c.d.end(), [](const std::pair<UINT, std::vector<BYTE>>& x) { return x.first == CF_DIB || x.first == CF_DIBV5; }))) continue;      // 同一張圖不存兩份
    HANDLE h = GetClipboardData(f); if (!h) continue;
    std::vector<BYTE> b;
    if (f == CF_ENHMETAFILE) { const UINT n = GetEnhMetaFileBits(HENHMETAFILE(h), 0, nullptr); b.resize(n); if (!n || !GetEnhMetaFileBits(HENHMETAFILE(h), n, b.data())) continue; }
    else { const SIZE_T n = GlobalSize(h); if (!n || tot + n > (256u << 20)) continue; const void* p = GlobalLock(h); if (!p) continue; b.assign((const BYTE*)p, (const BYTE*)p + n); GlobalUnlock(h); }
    tot += b.size(); c.d.push_back({f, std::move(b)});
  }
  CloseClipboard(); c.ok = true; return c;
}
static HGLOBAL mem(const void* p, size_t n) { HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n ? n : 1); if (h) { void* q = GlobalLock(h); if (n) memcpy(q, p, n); GlobalUnlock(h); } return h; }
static void put(UINT f, HGLOBAL h) { if (h && !SetClipboardData(f, h)) GlobalFree(h); }
static void quiet(bool temp) {                     // 不要進 Win+V 歷史、不要同步到雲端；temp＝暫放的內容，剪貼簿工具也別記
  const DWORD zero = 0; for (auto* s : {L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard"}) put(RegisterClipboardFormatW(s), mem(&zero, sizeof zero));
  if (temp) put(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), mem(&zero, sizeof zero));
}
static void putClip(const Clip& c) {               // 還原使用者原本的剪貼簿
  if (!c.ok || !openClip()) return;
  EmptyClipboard();
  for (auto& x : c.d) if (x.first == CF_ENHMETAFILE) { HENHMETAFILE m = SetEnhMetaFileBits(UINT(x.second.size()), x.second.data()); if (m && !SetClipboardData(CF_ENHMETAFILE, m)) DeleteEnhMetaFile(m); } else put(x.first, mem(x.second.data(), x.second.size()));
  if (!c.d.empty()) quiet(false);
  CloseClipboard();
}
static bool putText(const std::u16string& t) { if (!openClip()) return false; EmptyClipboard(); put(CF_UNICODETEXT, mem((t + u'\0').data(), (t.size() + 1) * 2)); CloseClipboard(); return true; }
static bool readText(std::u16string* t) {          // 呼叫者已開啟剪貼簿
  HANDLE h = GetClipboardData(CF_UNICODETEXT); if (!h) return false; const wchar_t* p = (const wchar_t*)GlobalLock(h); if (!p) return false;
  const size_t n = GlobalSize(h) / 2; t->assign((const char16_t*)p, wcsnlen(p, n)); GlobalUnlock(h); return true;
}
// 沒有選取時，程式編輯器會改成複製整行：從剪貼簿的記號認出來
static bool wholeLine() {
  static const UINT A = RegisterClipboardFormatW(L"MSDEVLineSelect"), B = RegisterClipboardFormatW(L"VisualStudioEditorOperationsLineCutCopyClipboardTag"), C = RegisterClipboardFormatW(L"Chromium Web Custom MIME Data Format");
  if (IsClipboardFormatAvailable(A) || IsClipboardFormatAvailable(B)) return true;
  if (!IsClipboardFormatAvailable(C) || !openClip()) return false;
  bool r = false; HANDLE h = GetClipboardData(C); if (h) { const char* p = (const char*)GlobalLock(h); if (p) { const std::string s(p, std::min<size_t>(GlobalSize(h), 65536)); std::string k; for (char ch : std::string("\"isFromEmptySelection\":true")) { k += ch; k += '\0'; } r = s.find(k) != std::string::npos; GlobalUnlock(h); } }
  CloseClipboard(); return r;
}
// 請使用中的程式複製選取的文字（用 Ctrl+Insert：Ctrl+C 在終端機會中斷程式）。回傳 1 有文字、0 沒有選取（剪貼簿沒動）、2 選到的不是文字、3 沒有選取但剪貼簿被清空了（有些網頁編輯器會這樣）、-1 已經切到別的視窗
static int grab(HWND win, const Where& w, int ms, std::u16string* t) {
  if (GetForegroundWindow() != win) return -1;
  const DWORD s0 = GetClipboardSequenceNumber(); DWORD_PTR q; auto moved = [&](int wait) { const ULONGLONG t0 = GetTickCount64(); while (GetClipboardSequenceNumber() == s0) { if (GetTickCount64() - t0 > ULONGLONG(wait)) return false; Sleep(4); } return true; };
  bool ok = false;
  if (w.edit) { SendMessageTimeoutW(w.edit, WM_COPY, 0, 0, SMTO_ABORTIFHUNG, 800, &q); ok = moved(80); }
  if (!ok) { Keys().down(VK_CONTROL).tap(VK_INSERT).up(VK_CONTROL).send(); ok = moved(ms); }
  if (!ok) return GetForegroundWindow() == win ? 0 : -1;
  for (int i = 0; i < 12; i++) {                   // 有些程式分好幾次放資料，文字可能晚一點到
    if (openClip()) { const bool got = readText(t); const int kinds = CountClipboardFormats(); CloseClipboard(); if (got && !t->empty()) return 1; if ((got || !kinds) && i >= 2) return 3; }
    Sleep(15);
  }
  return 2;
}

// ---------------- 貼上：等對方真的讀走了，才還原剪貼簿 ----------------
static std::mutex gPutMx; static std::u16string gPut; static ULONGLONG gPutAt = 0; static DWORD gPutBy = 0; static bool gPutOn = false;
void enRender(UINT f) {                            // 介面執行緒：有程式來拿文字了
  if (f != CF_UNICODETEXT) return;
  std::u16string t; { std::lock_guard<std::mutex> l(gPutMx); t = gPut; if (!gPutAt) gPutAt = GetTickCount64(); DWORD pid = 0; HWND w = GetOpenClipboardWindow(); if (w) GetWindowThreadProcessId(w, &pid); if (!gPutBy) gPutBy = pid; }
  put(CF_UNICODETEXT, mem((t + u'\0').data(), (t.size() + 1) * 2));
}
void enRenderAll() { if (gPutOn && OpenClipboard(g.main)) { if (GetClipboardOwner() == g.main) enRender(CF_UNICODETEXT); CloseClipboard(); } }
static bool paste(uint32_t id, HWND win, const Where& w, const std::u16string& t, const Clip& keep) {
  DWORD pid = 0; GetWindowThreadProcessId(win, &pid);
  { std::lock_guard<std::mutex> l(gPutMx); gPut = t; gPutAt = 0; gPutBy = 0; gPutOn = true; }
  if (!openClip()) return false;
  EmptyClipboard(); SetClipboardData(CF_UNICODETEXT, nullptr); quiet(true); CloseClipboard();
  if (GetForegroundWindow() != win) { putClip(keep); return true; }
  const ULONGLONG t0 = GetTickCount64(); DWORD_PTR q; bool got = false, ours = true, freed = false, asked = false;
  if (w.edit) { asked = !SendMessageTimeoutW(w.edit, WM_PASTE, 0, 0, SMTO_ABORTIFHUNG, 1500, &q); std::lock_guard<std::mutex> l(gPutMx); asked = asked || gPutAt; }      // 標準編輯框直接請它貼上；沒反應才送按鍵
  if (!asked) Keys().shift(VK_INSERT).send();
  while (true) {
    Sleep(12); const ULONGLONG now = GetTickCount64(); ULONGLONG at; DWORD by; { std::lock_guard<std::mutex> l(gPutMx); at = gPutAt; by = gPutBy; }
    ours = GetClipboardOwner() == g.main; got = at != 0;
    if (!freed && (now - t0 > 900 || (got && now - at > 30))) { freed = true; rest(id); }
    if (!ours || (got && (by == pid ? now - at > 250 : now - t0 > (gQueue ? 500u : 1500u)))) break;      // 由別的程序代讀（或剪貼簿工具先讀）時，多等一下
    if (now - t0 > 4000) break;
  }
  { std::lock_guard<std::mutex> l(gPutMx); gPutOn = false; }
  if (got) { if (ours) putClip(keep); return true; }
  return !ours;                                    // 沒有人來拿：這個程式不接受貼上
}

// ---------------- 文字範圍 ----------------
static bool isBreak(char16_t c) { return c == '\r' || c == '\n' || c == '\v' || c == '\f' || c == '\t' || c == 0x2028 || c == 0x2029; }
static std::u16string norm(const std::u16string& s) { std::u16string r; for (char16_t c : s) if (c != '\r') r += c == 0xA0 ? u' ' : c; return r; }
static std::u16string tail(const std::u16string& s) { size_t p = s.size(); while (p > 0 && !isBreak(s[p - 1])) p--; while (p < s.size() && (s[p] == ' ' || s[p] == 0xA0 || s[p] == 0x3000)) p++; return s.substr(p); }
static int steps(const std::u16string& s) {        // 按幾次方向鍵可以走完（一個表情符號算一次）
  int n = 0; for (size_t i = 0; i < s.size(); i++) { const char16_t c = s[i]; if ((c >= 0xDC00 && c < 0xE000) || (c >= 0x300 && c < 0x370) || c == 0xFE0F || c == 0x20E3 || (c == '\n' && i && s[i - 1] == '\r')) continue; if (c == 0x200D) { i++; continue; } n++; } return n;
}
// 收起往前選的範圍，回到原本的游標位置（＝選取的結尾）。sel＝選到的文字（空白＝不知道）；maybe＝可能根本沒有選到
static void collapse(HWND win, const Where& w, const std::u16string& sel, bool maybe = false) {
  if (GetForegroundWindow() != win) return;
  if (w.jump) { if (!maybe) Keys().tap(VK_RIGHT).send(); return; }
  if (sel.empty()) { Keys().tap(VK_RIGHT).send(); return; }
  const int n = steps(sel); Keys().shift(VK_RIGHT, n).send();      // 其他程式按 → 不一定會回到結尾，照原路走回去；再確認一次沒有留下選取
  std::u16string s; if (grab(win, w, std::min(150 + n, 800), &s) == 1 && !s.empty()) { const bool less = s.size() <= sel.size() && sel.compare(sel.size() - s.size(), s.size(), s) == 0; Keys().shift(less ? VK_RIGHT : VK_LEFT, steps(s)).send(); }
}

// 讀取要修的文字；失敗時 why 說明原因
static bool gather(HWND win, Job* o, std::string* why) {
  const Where w = whereIs(win); if (w.secret) { *why = "這裡是密碼欄，不會讀取"; return false; }
  letGo(); const Clip keep = saveClip(); std::u16string t, u; int r = 0; bool* line = &o->line; *line = false; bool touched = false; DWORD a = 0, b = 0;
  if (w.edit && editSel(w.edit, &a, &b)) {         // 標準編輯框：直接選、直接讀，不必送按鍵
    *line = a == b; if (*line) setSel(w.edit, b > 4000 ? b - 4000 : 0, b);
    r = grab(win, w, 350, &t); touched = r > 0;
    if (*line) { setSel(w.edit, b, b); o->skip = -1; t = tail(t); if (r == 1 && t.empty()) *why = "游標前面沒有文字。請先選取要修的英文，再按一次快捷鍵"; }
    if (r == 0) *why = "讀不到這裡的文字";
  } else { r = grab(win, w, 400, &t); touched = r > 0; if (r == 3 || (r == 1 && wholeLine())) r = 0; }
  if (r != 0 || !why->empty()) {}
  else if (w.noLine) *why = "請先選取要修的英文，再按一次快捷鍵";
  else {
    *line = true; Keys().shift(VK_HOME).send(); r = grab(win, w, 1500, &t); touched = touched || r > 0; if (r == 3) r = 0; auto one = [](const std::u16string& x) { return std::none_of(x.begin(), x.end(), isBreak); };
    if (r == 1 && one(t)) {                        // 長的句子可能折成好幾行：往前多選一個字，看是不是同一段
      Keys().shift(VK_LEFT).send();
      if (grab(win, w, 900, &u) == 1 && norm(u) != norm(t)) {
        Keys().shift(VK_RIGHT).send();             // 先退回行首：瀏覽器從上一行的行尾往上選，會卡在折行的地方
        bool more = !isBreak(u[0]) && norm(u).size() <= norm(t).size() + 4;               // 一次多出一大串：是以「區塊」為單位的編輯器，不再往上
        for (int add = 5; more && o->ups < 40 && t.size() < 1500; add = 10) {      // 往上選幾行，直到看見換行或不能再往上
          Keys().shift(VK_UP, add).shift(VK_HOME).send(); if (grab(win, w, 1500, &u) != 1) break;
          more = norm(u).size() > norm(t).size() && one(u); if (norm(u).size() >= norm(t).size()) { t = u; o->ups += add; }
        }
      }
    }
    if (r == 1) collapse(win, w, t); else collapse(win, w, u"", true);
    u = tail(t); o->skip = steps(t.substr(0, t.size() - u.size())); t = u;
    if (r == 0 || (r == 1 && t.empty())) *why = "游標前面沒有讀到文字。請先選取要修的英文，再按一次快捷鍵";
  }
  if (r == 2) *why = "這裡沒有可以修的文字";
  if (touched) { Sleep(20); putClip(keep); }
  if (r == -1) *why = "";
  if (r != 1 || !why->empty()) return false;
  if (!ss::enHas(t)) { *why = "這裡沒有英文"; return false; }
  if (t.size() > size_t(*line ? 1500 : 4000)) { *why = *line ? "這一段太長了，請先選取要修的部分" : "一次最多修 4,000 個字，請少選一點"; return false; }
  o->orig = t; return true;
}
// 重新選取剛才那一段，並核對內容完全相同。got＝最後選到的文字
static bool selectBack(HWND win, const Where& w, const Job& j, std::u16string* got) {
  const std::u16string a = norm(j.orig); const int n = steps(j.orig);
  auto check = [&](int pressed) {                  // 有些程式的步數算不準（表情符號、段落之間）：差一點點就自己補
    for (int i = 0; i < 4; i++) {
      got->clear(); if (grab(win, w, 900 + 12 * pressed, got) != 1) return false;
      const std::u16string b = norm(*got); if (a == b) return true;
      WORD k; if (b.size() < a.size() && a.compare(a.size() - b.size(), b.size(), b) == 0) { pressed = std::max(1, steps(a) - steps(b)); k = VK_LEFT; }
      else if (b.size() > a.size() && b.compare(b.size() - a.size(), a.size(), a) == 0) { pressed = std::max(1, steps(b) - steps(a)); k = VK_RIGHT; }
      else return false;
      if (pressed > 60) return false;
      Keys().shift(k, pressed).send();
    }
    return false;
  };
  if (j.skip >= 0 && j.skip < n) {                 // 照讀取時的走法，按鍵少很多
    Keys k; k.shift(VK_HOME); if (j.ups) k.shift(VK_UP, j.ups).shift(VK_HOME);
    k.shift(VK_RIGHT, j.skip).send(); if (check(j.ups + j.skip)) return true;
    if (GetForegroundWindow() != win) return false;
    collapse(win, w, *got); Sleep(30);
  }
  Keys().shift(VK_LEFT, n).send(); return check(n);
}
static void applyApp(uint32_t id, const Job& j) {
  const Where w = whereIs(j.win); letGo(); const Clip keep = saveClip(); std::u16string t;
  bool same; DWORD a = 0, b = 0; const bool ed = j.line && w.edit && editSel(w.edit, &a, &b) && a == b && b >= j.orig.size();
  if (ed) { setSel(w.edit, b - DWORD(j.orig.size()), b); same = grab(j.win, w, 700, &t) == 1 && norm(t) == norm(j.orig); }
  else if (j.line) same = selectBack(j.win, w, j, &t); else same = grab(j.win, w, 700, &t) == 1 && norm(t) == norm(j.orig);
  if (GetForegroundWindow() != j.win) { putClip(keep); return; }
  if (!same) { if (ed) setSel(w.edit, b, b); else if (j.line) collapse(j.win, w, t); putText(j.fixed); say(id, "內容已經改變，所以沒有更動原文。\n改好的英文已放進剪貼簿，按 Ctrl+V 就能貼上", u"", 7000); return; }
  if (!paste(id, j.win, w, j.fixed, keep)) { putText(j.fixed); say(id, "這裡貼不進去。改好的英文已放進剪貼簿，請按 Ctrl+V 貼上", u"", 7000); }
}

// ---------------- 游標位置 ----------------
static bool sysCaret(HWND w, RECT* r) {
  GUITHREADINFO gi{}; gi.cbSize = sizeof gi; if (!GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &gi) || !gi.hwndCaret) return false;
  RECT q = gi.rcCaret; if (q.bottom - q.top < 4) { if (!q.left && !q.top) return false; q.bottom = q.top + 22; }      // Qt 程式只給位置，沒有高度
  MapWindowPoints(gi.hwndCaret, nullptr, (POINT*)&q, 2); *r = q; return true;
}
struct Acc { HWND w; RECT r{}; std::atomic<bool> ok{false}; };
static DWORD WINAPI accRun(void* p) {              // 瀏覽器等沒有系統游標的程式：由協助工具介面取得
  std::shared_ptr<Acc> a = *(std::shared_ptr<Acc>*)p; delete (std::shared_ptr<Acc>*)p; CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  HMODULE m = LoadLibraryW(L"oleacc.dll"); auto f = m ? (HRESULT(WINAPI*)(HWND, DWORD, REFIID, void**))(void*)GetProcAddress(m, "AccessibleObjectFromWindow") : nullptr;
  static const GUID ID = {0x618736E0, 0x3C3D, 0x11CF, {0x81, 0x0C, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}}; IAccessible* o = nullptr;
  if (f && SUCCEEDED(f(a->w, DWORD(OBJID_CARET), ID, (void**)&o)) && o) { long x = 0, y = 0, cx = 0, cy = 0; VARIANT v; v.vt = VT_I4; v.lVal = CHILDID_SELF; if (SUCCEEDED(o->accLocation(&x, &y, &cx, &cy, v)) && cy > 3 && (x || y)) { a->r = {x, y, x + cx, y + cy}; a->ok = true; } o->Release(); }
  CoUninitialize(); return 0;
}
static RECT findCaret(HWND w) {
  RECT r{}, wr{}; if (sysCaret(w, &r)) return r;
  GetWindowRect(w, &wr); GUITHREADINFO gi{}; gi.cbSize = sizeof gi; HWND f = GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &gi) && gi.hwndFocus ? gi.hwndFocus : w;
  auto a = std::make_shared<Acc>(); a->w = f; auto* p = new std::shared_ptr<Acc>(a); HANDLE t = CreateThread(nullptr, 0, accRun, p, 0, nullptr);
  if (t) { WaitForSingleObject(t, 400); CloseHandle(t); } else delete p;
  if (a->ok && a->r.left >= wr.left - 8 && a->r.left <= wr.right && a->r.top >= wr.top - 8 && a->r.top <= wr.bottom) return a->r;
  POINT m; GetCursorPos(&m); if (PtInRect(&wr, m)) return {m.x, m.y - 10, m.x, m.y + 14};                          // 真的拿不到：放在滑鼠旁邊，或視窗下方
  const LONG x = (wr.left + wr.right) / 2 - 160; return {x, wr.bottom - 110, x, wr.bottom - 86};
}

// ---------------- 流程 ----------------
static DWORD WINAPI work(void* arg) {
  const uint32_t id = uint32_t(uintptr_t(arg)); Src src; HWND win; std::u16string t, fixed, zh; std::string why; Job o;
  { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id != id) return 0; src = E.src; win = E.win; t = E.orig; why = E.pre; }
  if (!why.empty()) { if (src == S_APP) { const RECT at = findCaret(win); std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id == id) { E.at = at; E.atOk = true; } } say(id, why, u"", 6000); return 0; }
  if (src == S_APP) {
    if (!enter()) { say(id, "忙線中，請再按一次"); return 0; }
    const bool ok = gather(win, &o, &why); gBusy = false; t = o.orig;
    if (!alive(id)) return 0;
    if (!ok && why.empty()) { { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id == id) shut(); } poke(); return 0; }
    Sleep(ok ? 30 : 0); const RECT at = findCaret(win);
    { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id != id) return 0; E.at = at; E.atOk = true; E.orig = t; E.line = o.line; E.ups = o.ups; E.skip = o.skip; }
    if (!ok) { say(id, why); return 0; }
    poke();
  } else if (src == S_COMP) {
    bool need; { std::lock_guard<std::recursive_mutex> l(g.mx); need = E.id == id && !E.atOk; }      // 有些程式不提供組字位置：一定要讓使用者看得到預覽
    if (need) { const HWND f = GetForegroundWindow(); const RECT at = f ? findCaret(f) : RECT{200, 200, 200, 224}; { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id != id) return 0; E.at = at; E.atOk = true; } poke(); }
  }
  std::vector<std::string> odd; if (!aiEnglish(t, &fixed, &zh, &odd, &why)) { say(id, why.empty() ? "AI 沒有回應，請再試一次" : why, u"", 6000); return 0; }
  ss::EnDiff d = ss::enDiff(t, fixed); const bool none = d.n == 0 && norm(t) == norm(fixed);
  if (none && odd.empty()) { say(id, "英文沒有需要修的地方", zh, 6000); return 0; }
  if (none) { std::string s; for (auto& x : odd) s += (s.empty() ? "" : "、") + x; say(id, "AI 覺得不用改。\n不過字典裡沒有：" + s, zh, 8000); return 0; }
  RECT cr{}; const bool cok = src == S_APP && sysCaret(win, &cr);
  { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id != id || E.phase != P_WORK) return 0; E.based = cok; E.baseX = cr.left; E.armed = false; E.fixed = fixed; E.zh = zh; E.diff = d; E.phase = P_ASK; E.until = GetTickCount64() + 90000; }
  poke(); return 0;
}
static DWORD WINAPI applyRun(void* arg) {
  Job* j = (Job*)arg; if (enter()) { applyApp(j->id, *j); gBusy = false; } else say(j->id, "忙線中，請再按一次");
  { std::lock_guard<std::recursive_mutex> l(g.mx); if (E.id == j->id && E.phase == P_APPLY) shut(); } poke(); delete j; return 0;
}
static bool spawn(LPTHREAD_START_ROUTINE f, void* p) { HANDLE t = CreateThread(nullptr, 0, f, p, 0, nullptr); if (t) CloseHandle(t); return t != nullptr; }

// 開始檢查。呼叫者持鎖
static void begin(Src src, HWND win, const std::shared_ptr<Client>& c) {
  const uint32_t id = E.id + 1; E = Job(); E.id = id; E.src = src; E.win = win; E.c = c; E.phase = P_WORK; E.until = GetTickCount64() + 60000;
  std::string& why = E.pre;
  if (src == S_COMP) { E.at = c->caret; E.atOk = c->caretState == 1; E.orig = c->s->fullText(); }
  if (src == S_TRY) { E.orig = W2U(tryoutLine(&E.at)); E.atOk = true; }
  if (!aiReady(&why)) {}
  else if (src == S_COMP) { if (c->noAi || c->priv) why = "這個程式或欄位設定為不使用 AI"; else if (!c->s->englishParts(&E.parts) || !ss::enHas(E.orig)) why = "這句沒有英文"; }
  else if (src == S_TRY) { if (!ss::enHas(E.orig)) why = "這一行沒有英文，先打一句試試看"; }
  else { const std::wstring x = exeName(win); std::wstring list = L";" + A2W(g.cfg.blockApps) + L";"; for (auto& ch : list) ch = wchar_t(towlower(ch)); if (!x.empty() && list.find(L";" + x + L";") != std::wstring::npos) why = "這個程式設定為不使用 AI"; }
  if (!spawn(work, (void*)uintptr_t(id))) shut();
  poke();
}
// 用快捷鍵或滑鼠採用時，輸入法元件不一定正在詢問：輕按一下 End（組字游標本來就在句尾），讓它來拿新的內容
static DWORD WINAPI nudge(void* w) { letGo(); if (GetForegroundWindow() == HWND(w)) Keys().tap(VK_END).send(); return 0; }
// 採用。byKey＝由輸入法元件送來的按鍵。呼叫者持鎖
static void accept(bool byKey = false) {
  if (E.phase != P_ASK || !E.atOk) return;
  if (E.src == S_COMP) { auto c = E.c; const uint32_t id = E.id; if (c->s->applyEnglish(E.parts, E.fixed)) { c->seq++; publish(c); shut(); if (!byKey && !c->local) spawn(nudge, GetForegroundWindow()); } else say(id, "內容已經改變，所以沒有更動"); poke(); return; }
  if (E.src == S_TRY) { const uint32_t id = E.id; if (tryoutReplace(U2W(E.orig), U2W(E.fixed))) shut(); else say(id, "內容已經改變，所以沒有更動"); poke(); return; }
  E.phase = P_APPLY; E.since = GetTickCount64(); E.slow = false; E.until = E.since + 15000; Job* j = new Job(E); if (!spawn(applyRun, j)) { delete j; shut(); } poke();
}

// ---------------- 介面執行緒 ----------------
static bool gHot[5];
static bool hot(int id, UINT vk, bool want) {      // 回傳是否還要再試（按著的鍵先不放掉，免得連發跑進使用者的程式）
  if (want && !gHot[id]) gHot[id] = RegisterHotKey(g.main, id, MOD_NOREPEAT, vk) != 0;
  if (!want && gHot[id]) { if (held(int(vk))) return true; UnregisterHotKey(g.main, id); gHot[id] = false; }
  return false;
}
static void sync(bool draw) {
  Phase p; Src s; EnView v; RECT at; bool ok, slow; int hold; { std::lock_guard<std::recursive_mutex> l(g.mx); p = E.phase; slow = E.slow; s = E.src; at = E.at; ok = E.atOk; hold = E.hold; v.zh = E.zh; if (p == P_WORK || p == P_APPLY) { v.msg = p == P_WORK ? L"正在檢查英文…" : L"套用中…"; v.zh.clear(); } else if (p == P_MSG) v.msg = A2W(E.msg); else if (p == P_ASK) { v.ask = true; v.fixed = E.fixed; v.orig = E.orig; v.diff = E.diff; } }
  bool again = hot(HK_TAB, VK_TAB, (p == P_ASK || p == P_APPLY) && s != S_COMP); again = hot(HK_ENTER, VK_RETURN, (p == P_ASK || p == P_APPLY) && s != S_COMP) || again; again = hot(HK_ESC, VK_ESCAPE, (p == P_ASK || p == P_WORK || p == P_APPLY) && s != S_COMP) || again;
  v.tab = s == S_COMP || gHot[HK_TAB]; v.enter = s == S_COMP || gHot[HK_ENTER];
  if (draw) uiEnglish(ok && p != P_NONE && (p != P_APPLY || slow) ? &v : nullptr, at);
  if (p != P_NONE || again || hold) SetTimer(g.main, T_ENGLISH, 60, nullptr); else KillTimer(g.main, T_ENGLISH);
}
bool enRegister() {
  int k; { std::lock_guard<std::recursive_mutex> l(g.mx); k = g.cfg.enKey; }
  UnregisterHotKey(g.main, HK_EN); static const UINT VK[] = {'E', 'G', 'F'};
  return k < 0 || k > 2 || RegisterHotKey(g.main, HK_EN, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK[k]);
}
void enHotkey(int id) {
  { std::lock_guard<std::recursive_mutex> l(g.mx);
    if (id == HK_EN) {
      if (E.phase == P_ASK) accept();
      else if (E.phase == P_NONE || E.phase == P_MSG) {
        HWND w = GetForegroundWindow(); auto c = g.active.lock(); const bool comp = c && c->focused && c->s->composing();
        if (w) begin(comp ? S_COMP : w == tryoutWindow() ? S_TRY : S_APP, w, comp ? c : nullptr);
      }
    } else if (id == HK_ESC) { if (E.phase == P_ASK || E.phase == P_WORK) shut(); }
    else accept();
  }
  sync(true);
}
void enMessage(WPARAM w, LPARAM) {                 // 0＝重畫；1、2＝用滑鼠按了採用、不要
  if (w) { std::lock_guard<std::recursive_mutex> l(g.mx); if (w == 1) accept(); else if (E.phase != P_APPLY) shut(); }
  sync(true);
}
// 預覽時使用者又繼續打字了嗎？看游標有沒有移動；沒有系統游標的程式（瀏覽器）改看空白、倒退、方向鍵和滑鼠左鍵（不看任何字母鍵）。呼叫者持鎖
static bool typedOn() {
  if (E.src == S_TRY) return W2U(tryoutLine(nullptr)) != E.orig;
  RECT r; if (E.based) return sysCaret(E.win, &r) && std::abs(r.left - E.baseX) > 2;
  bool hit = false; for (int k : {VK_SPACE, VK_BACK, VK_DELETE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_HOME, VK_END}) hit = GetAsyncKeyState(k) != 0 || hit;
  POINT m{}; if (GetAsyncKeyState(VK_LBUTTON) != 0 && GetCursorPos(&m) && !uiEnglishHit(m)) hit = true;
  if (!E.armed) { E.armed = true; return false; }                                // 第一次只是把先前按過的記號清掉
  return hit;
}
void enTick() {
  bool draw = false;
  { std::lock_guard<std::recursive_mutex> l(g.mx); const Phase was = E.phase; const uint32_t id = E.id;
    if (E.hold && (!held(E.hold) || GetTickCount64() > E.holdEnd)) E.hold = 0;
    if (E.phase != P_NONE) {
      if (GetTickCount64() > E.until) shut();
      else if (E.phase == P_APPLY) { if (!E.slow && GetTickCount64() - E.since > 300) E.slow = draw = true; }
      else if (E.src != S_COMP) {
        if (GetForegroundWindow() != E.win) shut();                              // 換到別的視窗
        else if (E.phase == P_ASK && typedOn()) shut();
      } else if (!E.c->focused) shut();
      else if (E.phase != P_MSG) {
        ss::Session::EnParts now; if (!E.c->s->englishParts(&now) || now.seg != E.parts.seg || now.han.size() != E.parts.han.size()) shut();
        else if (now.han != E.parts.han) {         // 等待時中文被自動改正了：預覽也跟著更新
          auto swap = [&](std::u16string& t) { size_t h = 0; for (char16_t& c : t) if (h < now.han.size() && c == E.parts.han[h]) c = now.han[h++]; }; swap(E.orig); swap(E.fixed); E.parts = now; draw = true;
        }
      }
    }
    draw = draw || E.phase != was || E.id != id;
  }
  sync(draw);
}
void enStop() { { std::lock_guard<std::recursive_mutex> l(g.mx); shut(); } for (int i = HK_EN; i <= HK_ESC; i++) UnregisterHotKey(g.main, i); }

// 組字中：Tab 開始檢查；預覽時 Tab／Enter 採用、Esc 不要；按其他鍵就收起來、照常打字。呼叫者持鎖
bool enComposing(const std::shared_ptr<Client>& c, const ss::KeyInput& k) {
  if (E.hold && E.hold == k.vk) return true;                                      // 同一次按鍵的連發
  if (E.phase == P_MSG) { shut(); poke(); }
  if (E.phase == P_ASK || E.phase == P_WORK) {
    if (E.src != S_COMP || E.c != c) { if (E.phase == P_ASK) { shut(); poke(); } return false; }
    if (E.phase == P_ASK && E.atOk && !k.ctrl && !k.alt && !k.shift && (k.vk == VK_TAB || k.vk == VK_RETURN)) { accept(true); holdKey(k.vk); return true; }
    if (k.vk == VK_ESCAPE) { shut(); holdKey(k.vk); poke(); return true; }
    if (k.vk == VK_TAB) return true;
    shut(); poke(); return false;
  }
  if (k.vk != VK_TAB || k.shift || k.ctrl || k.alt || !c->s->composing() || !c->s->view().ghost.empty() || c->s->view().candOpen || c->noAi || c->priv || !aiReady(nullptr) || !ss::enHas(c->s->fullText())) return false;
  begin(S_COMP, nullptr, c); holdKey(VK_TAB); return true;
}
bool enActive(const std::shared_ptr<Client>& c) { return E.src == S_COMP && E.c == c && (E.phase == P_ASK || E.phase == P_WORK); }
