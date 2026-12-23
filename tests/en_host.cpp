// 英文修正的端對端測試：真的開一個有編輯框的視窗、真的送按鍵、真的用剪貼簿
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <richedit.h>
#include <cstdio>
#include <string>
#include <vector>
using std::wstring;
static int bad = 0, good = 0; static HWND gW, gE, gOther; static DWORD gT; static bool gPassword = false;
static std::string A(const wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr); std::string s(size_t(n), 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), &s[0], n, nullptr, nullptr); return s; }
#define CHECK(c, ...) do { if (c) good++; else { bad++; printf("FAIL %d %s | ", __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } fflush(stdout); } while (0)
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_SIZE && gE && h == gW) MoveWindow(gE, 0, 0, LOWORD(l), HIWORD(l), TRUE); if (m == WM_SETFOCUS && h == gW) SetFocus(gE); if (m == WM_DESTROY) PostQuitMessage(0); return DefWindowProcW(h, m, w, l); }
struct Mk { const wchar_t* cls; DWORD style; int w; };
// 模擬各種程式的脾氣：同一個編輯框，換掉幾個按鍵的行為
static wstring gKind; static WNDPROC gOld;
static bool is(const wchar_t* k) { return gKind == k; }
static void copyAs(bool line) { DWORD a, b; CallWindowProcW(gOld, gE, EM_GETSEL, WPARAM(&a), LPARAM(&b)); int n = GetWindowTextLengthW(gE); wstring t(size_t(n) + 1, 0); GetWindowTextW(gE, &t[0], n + 1); t.resize(size_t(n));
  wstring c = t.substr(a, b - a); if (is(L"chrome")) while (!c.empty() && (c[0] == '\r' || c[0] == '\n')) c.erase(0, 1);          // 瀏覽器：從上一段結尾開始選，複製出來沒有開頭的換行
  if (line) { size_t s = t.rfind(L'\n', a ? a - 1 : 0); s = s == wstring::npos ? 0 : s + 1; size_t e = t.find(L"\r\n", a); c = t.substr(s, (e == wstring::npos ? t.size() : e) - s) + L"\r\n"; } if (c.empty()) return;
  if (is(L"slow")) Sleep(180); while (!OpenClipboard(gW)) Sleep(3); EmptyClipboard(); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (c.size() + 1) * 2); memcpy(GlobalLock(g), c.c_str(), (c.size() + 1) * 2); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); if (line) SetClipboardData(RegisterClipboardFormatW(L"MSDEVLineSelect"), GlobalAlloc(GMEM_MOVEABLE, 1)); CloseClipboard(); }
static LRESULT CALLBACK moody(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_KEYDOWN) {
    const bool ct = GetKeyState(VK_CONTROL) < 0, sh = GetKeyState(VK_SHIFT) < 0; DWORD a, b; CallWindowProcW(gOld, h, EM_GETSEL, WPARAM(&a), LPARAM(&b));
    if (is(L"slow")) Sleep(1);
    if ((is(L"chrome") || is(L"vscode")) && w == VK_RIGHT && !sh && a != b) { CallWindowProcW(gOld, h, EM_SETSEL, b, b); return 0; }
    if (w == VK_INSERT && ct) { if (is(L"onlyc") || is(L"none")) return 0; if (is(L"vscode") && a == b) copyAs(true); else copyAs(false); return 0; }
    if (w == 'C' && ct) { if (!is(L"none")) copyAs(false); return 0; }
    if (w == VK_INSERT && sh) { if (is(L"nopaste")) return 0; if (is(L"slow")) Sleep(400); }
  }
  if (m == WM_CHAR && w == 3) return 0;
  LRESULT r = CallWindowProcW(gOld, h, m, w, l); if (is(L"chrome") || is(L"nocaret")) DestroyCaret();          // 沒有系統游標的程式
  return r;
}
static DWORD WINAPI ui(void* p) {
  Mk* k = (Mk*)p; WNDCLASSW c{}; const wchar_t* TOP = is(L"chrome") || is(L"vscode") ? L"Chrome_WidgetWin_1" : L"EnHost"; c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"EnHost"; c.hbrBackground = HBRUSH(COLOR_WINDOW + 1); c.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&c); c.lpszClassName = L"Chrome_WidgetWin_1"; RegisterClassW(&c);
  gW = CreateWindowW(TOP, L"測試", WS_OVERLAPPEDWINDOW, 60, 80, k->w, 300, nullptr, nullptr, c.hInstance, nullptr); gOther = CreateWindowW(L"EnHost", L"別的視窗", WS_OVERLAPPEDWINDOW, 700, 80, 300, 200, nullptr, nullptr, c.hInstance, nullptr);
  gE = CreateWindowW(k->cls, L"", WS_CHILD | WS_VISIBLE | k->style, 0, 0, k->w - 10, 260, gW, nullptr, c.hInstance, nullptr); SendMessageW(gE, WM_SETFONT, WPARAM(GetStockObject(DEFAULT_GUI_FONT)), 0);
  if (!gKind.empty()) gOld = WNDPROC(SetWindowLongPtrW(gE, GWLP_WNDPROC, LONG_PTR(moody)));
  ShowWindow(gOther, SW_SHOWNOACTIVATE); ShowWindow(gW, SW_SHOW); SetForegroundWindow(gW); SetFocus(gE); MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); } return 0;
}
static void key(WORD vk, bool up) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = vk; i.ki.wScan = WORD(MapVirtualKeyW(vk, 0)); i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0; if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT) i.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY; SendInput(1, &i, sizeof i); }
static void tap(WORD vk) { key(vk, false); Sleep(40); key(vk, true); Sleep(40); }
static WORD gKey = 'E';
static void hot(int hold = 60) { key(VK_CONTROL, false); key(VK_MENU, false); key(gKey, false); Sleep(DWORD(hold)); key(gKey, true); key(VK_MENU, true); key(VK_CONTROL, true); }
static HWND panel() { HWND h = FindWindowW(L"ShunShouPanel", L"ShunShouEnglish"); return h && IsWindowVisible(h) ? h : nullptr; }
static RECT gR; static bool panelBig() { HWND h = panel(); if (!h) return false; GetWindowRect(h, &gR); return gR.bottom - gR.top > 80; }      // 預覽（三段文字）比一行訊息高得多
static bool waitFor(bool (*f)(), int ms) { for (int t = 0; t < ms; t += 20) { if (f()) return true; Sleep(20); } return f(); }
static bool gone() { return !panel(); }
static bool shown() { return panel() != nullptr; }
static wstring text() { int n = GetWindowTextLengthW(gE); wstring s(size_t(n) + 1, 0); n = GetWindowTextW(gE, &s[0], n + 1); s.resize(size_t(n)); return s; }
static void set(const wstring& t, int a = -1, int b = -1) { SetForegroundWindow(gW); SetWindowTextW(gE, t.c_str()); int n = GetWindowTextLengthW(gE); if (a < 0) a = b = n; SendMessageW(gE, EM_SETSEL, WPARAM(a), LPARAM(b)); SendMessageW(gE, EM_SCROLLCARET, 0, 0); Sleep(60); }
static void sel(DWORD* a, DWORD* b) { SendMessageW(gE, EM_GETSEL, WPARAM(a), LPARAM(b)); }
static void setClip(const wstring& t) { UINT h = RegisterClipboardFormatW(L"HTML Format"), z = RegisterClipboardFormatW(L"MyPrivateThing"); while (!OpenClipboard(gW)) Sleep(5); EmptyClipboard(); auto put = [](UINT f, const void* p, size_t n) { HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n); memcpy(GlobalLock(g), p, n); GlobalUnlock(g); SetClipboardData(f, g); }; put(CF_UNICODETEXT, t.c_str(), (t.size() + 1) * 2); put(h, "<b>x</b>", 9); put(z, "\1\2\3\0\4", 5); CloseClipboard(); }
static wstring clip(bool* rest = nullptr) { wstring r; while (!OpenClipboard(gW)) Sleep(5); HANDLE h = GetClipboardData(CF_UNICODETEXT); if (h) { r = (wchar_t*)GlobalLock(h); GlobalUnlock(h); } if (rest) { HANDLE a = GetClipboardData(RegisterClipboardFormatW(L"HTML Format")), b = GetClipboardData(RegisterClipboardFormatW(L"MyPrivateThing")); *rest = a && b && !strcmp((char*)GlobalLock(a), "<b>x</b>") && !memcmp(GlobalLock(b), "\1\2\3\0\4", 5); if (a) GlobalUnlock(a); if (b) GlobalUnlock(b); } CloseClipboard(); return r; }
static void settle(int ms) { Sleep(DWORD(is(L"slow") ? ms * 3 + 600 : ms)); }          // 等程式貼完
static bool clipBack() { bool r = false; return clip(&r) == L"原本剪貼簿的內容" && r; }
#define PRE 6000
static void start(bool big = true) { hot(); CHECK(waitFor(shown, 4000), "沒有出現提示"); if (big) CHECK(waitFor(panelBig, PRE), "沒有出現預覽"); }
static void shot(const char* n) { std::string c = std::string("Z:\\tmp\\en_") + n + ".flag"; FILE* f = fopen(c.c_str(), "w"); if (f) fclose(f); for (int i = 0; i < 60 && GetFileAttributesA(c.c_str()) != INVALID_FILE_ATTRIBUTES; i++) Sleep(50); }      // 請外面的腳本截圖
int wmain(int ac, wchar_t** av) {
  const wstring mode = ac > 1 ? av[1] : L"ok"; const bool rich = ac > 2 && wstring(av[2]) == L"rich"; if (rich) LoadLibraryW(L"riched20.dll");
  const bool plain = ac > 2 && !rich; if (plain && wstring(av[2]) != L"plain") gKind = av[2]; if (plain) { WNDCLASSW c{}; GetClassInfoW(nullptr, L"EDIT", &c); c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SomeBox"; c.style &= ~UINT(CS_GLOBALCLASS); RegisterClassW(&c); }
  Mk k{rich ? RICHEDIT_CLASSW : plain ? L"SomeBox" : L"EDIT", DWORD(ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL | (mode == L"password" ? 0 : 0)), 460}; if (mode == L"password") k.style = ES_PASSWORD | ES_AUTOHSCROLL;
  CreateThread(nullptr, 0, ui, &k, 0, &gT); Sleep(900); const wchar_t* NL = rich ? L"\r\n" : L"\r\n"; DWORD a, b;
  setClip(L"原本剪貼簿的內容");
  if (mode == L"ok") {
    // 1. 沒有選取：修游標前面這一段；採用前原文不動
    set(L"I has recieve you're email yesterday."); start(); CHECK(text() == L"I has recieve you're email yesterday.", "採用前不可更動：%s", A(text()).c_str()); sel(&a, &b); CHECK(a == b && a == 37, "游標要回到原位 %lu %lu", a, b); CHECK(clipBack(), "讀取後剪貼簿要還原：%s", A(clip()).c_str()); shot("preview");
    tap(VK_TAB); CHECK(waitFor(gone, 3000), "採用後要收起來"); settle(500); CHECK(text() == L"I received your email yesterday.", "採用：%s", A(text()).c_str()); Sleep(1700); CHECK(clipBack(), "採用後剪貼簿要還原：%s", A(clip()).c_str());
    SendMessageW(gE, EM_UNDO, 0, 0); CHECK(text() == L"I has recieve you're email yesterday.", "可以還原：%s", A(text()).c_str());
    // 2. Esc：不要
    set(L"I very like this idea"); start(); tap(VK_ESCAPE); CHECK(waitFor(gone, 1500), "Esc 要收起來"); CHECK(text() == L"I very like this idea", "Esc 不改：%s", A(text()).c_str()); sel(&a, &b); CHECK(a == b && a == 21, "游標不動 %lu %lu", a, b); CHECK(clipBack(), "剪貼簿 %s", A(clip()).c_str());
    // 3. 之後 Tab、Enter 要能正常使用
    Sleep(200); tap(VK_RETURN); Sleep(150); tap('A'); Sleep(100); CHECK(text() == L"I very like this idea\r\na", "Enter 恢復正常：%s", A(text()).c_str()); tap(VK_TAB); Sleep(100); CHECK(text() == L"I very like this idea\r\na\t", "Tab 恢復正常：%s", A(text()).c_str());
    // 4. 有選取：只改選取的部分
    { wstring t = L"I very like it. I very like this one. I very like that."; set(t, 16, 37); start(); tap(VK_TAB); CHECK(waitFor(gone, 3000), "收起"); settle(600); CHECK(text() == L"I very like it. I really like this one. I very like that.", "只改選取：%s", A(text()).c_str()); Sleep(1500); CHECK(clipBack(), "剪貼簿"); }
    // 5. 一段折成好幾行：整段都要抓到，前一段不能動
    { wstring p1 = wstring(L"I very like the first paragraph and it should stay the same.") + NL + NL, p2 = L"We need to discussed this with the custumer before friday, because the custumer very like our product and they need more informations about the price, the schedule and the service that we can offer in the next few months. I has recieve you're email";
      set(p1 + p2); start(); shot("long"); CHECK(text() == p1 + p2, "採用前不可更動"); sel(&a, &b); CHECK(a == b, "游標回到原位 %lu %lu", a, b); tap(VK_TAB); CHECK(waitFor(gone, 4000), "收起"); Sleep(700);
      CHECK(text() == p1 + L"We need to discuss this with the customer before Friday, because the customer really like our product and they need more information about the price, the schedule and the service that we can offer in the next few months. I received your email", "整段：%s", A(text()).c_str()); Sleep(1500); CHECK(clipBack(), "剪貼簿"); }
    // 6. 只有兩行的短段落
    { wstring p1 = wstring(L"Hello") + NL, p2 = L"I has recieve you're email, thank you"; set(p1 + p2); start(); tap(VK_TAB); waitFor(gone, 3000); settle(600); CHECK(text() == p1 + L"I received your email, thank you", "短段落：%s", A(text()).c_str()); }
    // 7. 預覽時內容改變：不可亂改，改好的放剪貼簿
    set(L"I very like this idea", 0, 21); start(); SendMessageW(gE, EM_SETSEL, 0, 0); SendMessageW(gE, EM_REPLACESEL, TRUE, LPARAM(L"New ")); wstring now = text(); SendMessageW(gE, EM_SETSEL, 0, 8); tap(VK_TAB); Sleep(1500); CHECK(text() == now, "內容變了就不動：%s", A(text()).c_str()); CHECK(clip() == L"I really like this idea", "改好的在剪貼簿：%s", A(clip()).c_str()); CHECK(shown(), "要有說明"); shot("changed"); setClip(L"原本剪貼簿的內容");
    set(L"I very like this idea"); start(); SendMessageW(gE, EM_SETSEL, 0, 0); SendMessageW(gE, EM_REPLACESEL, TRUE, LPARAM(L"xx")); SendMessageW(gE, EM_SETSEL, 23, 23); now = text(); Sleep(400); if (panelBig()) { tap(VK_TAB); Sleep(2500); } CHECK(text() == now || text() == L"xxI really like this idea", "沒選取時內容變了：%s", A(text()).c_str()); setClip(L"原本剪貼簿的內容"); Sleep(200);
    // 8. 繼續打字：預覽自動收起來，不擋鍵盤
    set(L"I very like this idea"); start(); const bool nc = is(L"chrome") || is(L"nocaret"); Sleep(150); tap(nc ? WORD(VK_SPACE) : WORD('B')); CHECK(waitFor(gone, 1200), "繼續打字要收起來"); tap(VK_TAB); Sleep(100); CHECK(text() == (nc ? L"I very like this idea \t" : L"I very like this ideab\t"), "不擋鍵盤：%s", A(text()).c_str());
    // 9. 沒有英文、沒有文字、已經正確
    set(L"今天天氣很好，我們去散步吧"); start(false); Sleep(900); CHECK(!panelBig(), "沒有英文不該有預覽"); CHECK(text() == L"今天天氣很好，我們去散步吧", "不動"); CHECK(clipBack(), "剪貼簿"); shot("nochinese");
    set(L""); start(false); Sleep(1500); CHECK(!panelBig(), "空白"); CHECK(text().empty(), "空白不動：%s", A(text()).c_str()); CHECK(clipBack(), "剪貼簿");
    set(L"This sentence is fine."); start(false); Sleep(1800); CHECK(!panelBig(), "已經正確"); CHECK(shown(), "要告訴使用者沒問題"); shot("fine"); tap(VK_TAB); Sleep(100); CHECK(text() == L"This sentence is fine.\t", "訊息顯示時 Tab 照常：%s", A(text()).c_str());
    // 10. 中英夾雜
    set(L"我們 need to discussed 這件事 before friday"); start(); shot("mixed"); tap(VK_RETURN); CHECK(waitFor(gone, 3000), "Enter 也算採用"); settle(600); CHECK(text() == L"我們 need to discuss 這件事 before Friday", "夾雜：%s", A(text()).c_str());
    // 11. 再按一次快捷鍵＝採用
    set(L"I very like this idea"); start(); hot(); CHECK(waitFor(gone, 3500), "收起"); settle(700); CHECK(text() == L"I really like this idea", "再按一次：%s", A(text()).c_str());
    // 12. 換到別的視窗：收起來，不擋鍵盤
    set(L"I very like this idea"); start(); SetForegroundWindow(gOther); CHECK(waitFor(gone, 1200), "換視窗要收起來"); SetForegroundWindow(gW); Sleep(300); CHECK(text() == L"I very like this idea", "不動");
    // 13. 檢查到一半按 Esc
    set(L"I very like this idea"); hot(); CHECK(waitFor(shown, 3000), "提示"); tap(VK_ESCAPE); CHECK(waitFor(gone, 800), "取消"); Sleep(1800); CHECK(!panel(), "取消後不可再跳出來"); CHECK(text() == L"I very like this idea", "不動"); CHECK(clipBack(), "剪貼簿");
    // 14. 用滑鼠按「採用」
    set(L"I very like this idea"); start(); { RECT r; GetWindowRect(panel(), &r); PostMessageW(panel(), WM_LBUTTONDOWN, 0, MAKELPARAM(20, r.bottom - r.top - 12)); } CHECK(waitFor(gone, 3000), "收起"); settle(600); CHECK(text() == L"I really like this idea", "滑鼠採用：%s", A(text()).c_str());
    // 15. 按著快捷鍵不放、連按
    set(L"I very like this idea"); hot(900); CHECK(waitFor(panelBig, PRE), "預覽"); CHECK(text() == L"I very like this idea", "按久一點不可打出字：%s", A(text()).c_str()); tap(VK_ESCAPE); Sleep(300);
    set(L"I very like this idea"); for (int i = 0; i < 4; i++) { hot(30); Sleep(90); } Sleep(3500); CHECK(text() == L"I very like this idea" || text() == L"I really like this idea", "連按：%s", A(text()).c_str()); if (panel()) tap(VK_ESCAPE); Sleep(1500); CHECK(clipBack(), "連按後剪貼簿：%s", A(clip()).c_str());
    // 16. 前後空白、游標在段落中間
    set(L"  I very like this idea  "); start(); tap(VK_TAB); waitFor(gone, 3000); settle(600); CHECK(text() == L"  I really like this idea  ", "前後空白：[%s]", A(text()).c_str());
    set(L"I very like this idea and I very like you", 21, 21); start(); tap(VK_TAB); waitFor(gone, 3000); settle(600); CHECK(text() == L"I really like this idea and I very like you", "只到游標：%s", A(text()).c_str());
    // 17. 多行選取：換行保留
    { wstring t = wstring(L"I very like this.") + NL + L"I has recieve you're email." + NL; set(t, 0, -1); SendMessageW(gE, EM_SETSEL, 0, -1); start(); tap(VK_TAB); waitFor(gone, 3000); settle(700); CHECK(text() == wstring(L"I really like this.") + NL + L"I received your email." + NL, "多行：%s", A(text()).c_str()); }
    Sleep(1700); CHECK(clipBack(), "最後剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"mixed") {            // 中英混打：英文打錯要修，中文一個字都不能動
    struct { const wchar_t *t, *w; } v[] = {{L"你好i am verrr good boy", L"你好I am a very good boy"}, {L"昨天的 informations 我們 very like，謝謝", L"昨天的 information 我們 really like，謝謝"}, {L"第一行，不要動\r\n你好 i am verrr good boy，請問 friday 可以嗎？", L"第一行，不要動\r\n你好 I am a very good boy，請問 Friday 可以嗎？"}};
    for (auto& x : v) { set(x.t); start(); shot("mix"); CHECK(text() == x.t, "採用前不動：%s", A(text()).c_str()); tap(VK_TAB); CHECK(waitFor(gone, 4000), "收起"); settle(700); CHECK(text() == x.w, "中英混打：%s", A(text()).c_str()); }
    Sleep(1700); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"kept") {             // 有生字但 AI 保留：第一次多問一次，之後同一個字不再多問
    for (int i = 0; i < 2; i++) { set(L"I very like the qzxv thing"); start(); tap(VK_TAB); CHECK(waitFor(gone, 4000), "收起"); settle(700); CHECK(text() == L"I really like the qzxv thing", "%s", A(text()).c_str()); }
  } else if (mode == L"stubborn") {         // 看了兩次都不改：不能說「沒有需要修的地方」，要指出字典裡沒有的字
    set(L"你好i am verrr good boy"); start(false); Sleep(3500); CHECK(shown(), "要有說明"); shot("stubborn"); tap(VK_TAB); Sleep(300); CHECK(text() == L"你好i am verrr good boy\t", "只是說明，不可採用、不擋鍵盤：%s", A(text()).c_str()); Sleep(6500);
    set(L"This sentence is fine."); start(false); Sleep(2500); CHECK(shown() && !panelBig(), "沒問題"); shot("fine2"); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"error") {            // AI 出錯、亂回、動到中文：都要說明，而且不能改
    set(L"我們 very like this idea"); start(false); Sleep(ac > 3 ? DWORD(_wtoi(av[3])) : 2500); CHECK(!panelBig(), "不該有預覽"); CHECK(shown(), "要有說明"); shot("error"); CHECK(text() == L"我們 very like this idea", "不動：%s", A(text()).c_str()); CHECK(clipBack(), "剪貼簿"); tap(VK_TAB); Sleep(100); CHECK(text() == L"我們 very like this idea\t", "鍵盤正常：%s", A(text()).c_str());
  } else if (mode == L"emoji") {            // 表情符號、組合字：步數算不準時要能自己修正
    for (const wchar_t* t : {L"I very like this 😀 idea 👍🏽 and you", L"café 👨‍👩‍👧 I very like it", L"我們 very like 😀😀😀 informations"}) { wstring want = t; want.replace(want.find(L"very like"), 9, L"really like"); size_t q = want.find(L"informations"); if (q != wstring::npos) want.erase(q + 11, 1);
      set(wstring(L"Hello 😀\r\n") + t); start(); tap(VK_TAB); CHECK(waitFor(gone, 5000), "收起"); settle(700); CHECK(text() == L"Hello 😀\r\n" + want, "表情：%s", A(text()).c_str()); }
    Sleep(1700); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"typeon") {           // 沒有系統游標可看：預覽時使用者繼續打字，再按 Enter／Tab。不可改錯地方，也不可留下選取（否則下一個字會蓋掉整段）
    auto more = [](const wchar_t* t) { SendMessageW(gE, EM_REPLACESEL, TRUE, LPARAM(t)); };          // 內容變了，但不是按鍵造成的：預覽還在
    for (WORD k : {WORD(VK_RETURN), WORD(VK_TAB)}) {
      set(L"First line\r\nI very like this idea"); start(); more(L" ok"); Sleep(250); CHECK(panelBig(), "預覽還在"); tap(k); Sleep(2600); CHECK(text() == L"First line\r\nI very like this idea ok", "不可改到：%s", A(text()).c_str()); sel(&a, &b); CHECK(a == b, "不可留下選取 %lu %lu", a, b);
      CHECK(clip() == L"I really like this idea", "改好的在剪貼簿：%s", A(clip()).c_str()); CHECK(shown(), "要有說明"); tap('Z'); Sleep(80); CHECK(text().size() == 37 && text().find(L'z') != wstring::npos, "接著打字不會蓋掉：%s", A(text()).c_str()); setClip(L"原本剪貼簿的內容");
    }
    set(L"I very like this idea"); start(); Sleep(150); tap(VK_SPACE); CHECK(waitFor(gone, 700), "真的繼續打字就收起來"); tap('O'); tap(VK_RETURN); Sleep(100); CHECK(text() == L"I very like this idea o\r\n", "不擋 Enter：%s", A(text()).c_str());
    set(L"I very like this idea"); start(); key(VK_SHIFT, false); Sleep(120); key(VK_SHIFT, true); Sleep(400); CHECK(panelBig(), "單按 Shift 不收起來"); SetCursorPos(500, 500); Sleep(300); CHECK(panelBig(), "移動滑鼠不收起來"); SetCursorPos(300, 420); Sleep(200); tap(VK_TAB); waitFor(gone, 3000); Sleep(700); CHECK(text() == L"I really like this idea", "照樣可以採用：%s", A(text()).c_str());
    set(L"I very like this idea"); start(); SendMessageW(gE, EM_SETSEL, 20, 21); more(L""); Sleep(150); tap(VK_RETURN); Sleep(2600); CHECK(text() == L"I very like this ide", "刪一個字：%s", A(text()).c_str()); sel(&a, &b); CHECK(a == b, "不可留下選取 %lu %lu", a, b);
    set(L"I very like this idea"); start(); set(L""); tap(VK_RETURN); Sleep(2600); CHECK(text().empty(), "清空了：%s", A(text()).c_str());
  } else if (mode == L"refuse") {           // 沒金鑰、AI 關閉、列在不使用 AI 的程式：說明原因，什麼都不讀
    set(L"I very like this idea"); const DWORD q = GetClipboardSequenceNumber(); start(false); Sleep(1200); CHECK(shown() && !panelBig(), "只有說明"); shot("refuse"); CHECK(text() == L"I very like this idea", "不動"); CHECK(GetClipboardSequenceNumber() == q, "完全不碰剪貼簿"); sel(&a, &b); CHECK(a == b && a == 21, "游標不動");
  } else if (mode == L"other") {            // 換成別的快捷鍵、或不使用
    set(L"I very like this idea"); hot(); Sleep(1500); CHECK(!panel(), "Ctrl+Alt+E 沒有作用"); gKey = 'G'; if (ac > 3) { hot(); Sleep(1500); CHECK(!panel(), "不使用"); } else { start(); tap(VK_TAB); waitFor(gone, 3000); Sleep(700); CHECK(text() == L"I really like this idea", "Ctrl+Alt+G：%s", A(text()).c_str()); }
  } else if (mode == L"nocopy") {           // 完全不給複製的程式：不能動到文字，也不能留下選取
    set(L"I very like this idea"); start(false); Sleep(2500); CHECK(!panelBig(), "不該有預覽"); CHECK(shown(), "要有說明"); shot("nocopy"); sel(&a, &b); CHECK(a == b, "不可留下選取 %lu %lu", a, b); CHECK(text() == L"I very like this idea", "不動"); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"nopaste") {          // 不接受 Shift+Insert：說明改用 Ctrl+V，選取要留著
    set(L"I very like this idea"); start(); tap(VK_TAB); Sleep(5200); CHECK(text() == L"I very like this idea", "不動"); CHECK(shown(), "要有說明"); shot("nopaste"); CHECK(clip() == L"I really like this idea", "改好的在剪貼簿：%s", A(clip()).c_str()); key(VK_CONTROL, false); tap('V'); key(VK_CONTROL, true); Sleep(200); CHECK(text() == L"I really like this idea", "自己貼：%s", A(text()).c_str());
  } else if (mode == L"password") {         // 密碼欄：系統不讓複製，不可外流
    set(L"secret Password one"); start(false); Sleep(2500); CHECK(!panelBig(), "密碼欄不該有預覽"); CHECK(text() == L"secret Password one", "不動"); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  } else if (mode == L"loop") {             // 重複很多次
    for (int i = 0; i < 25; i++) { set(L"I very like this idea, number " + std::to_wstring(i)); hot(20 + i * 7 % 90); CHECK(waitFor(panelBig, PRE), "第 %d 次沒有預覽", i); tap(i % 3 == 2 ? VK_ESCAPE : i % 3 ? VK_RETURN : VK_TAB); CHECK(waitFor(gone, 3000), "收起"); Sleep(350); CHECK(text() == (i % 3 == 2 ? L"I very like this idea, number " : L"I really like this idea, number ") + std::to_wstring(i), "第 %d 次：%s", i, A(text()).c_str()); } Sleep(1700); CHECK(clipBack(), "剪貼簿：%s", A(clip()).c_str());
  }
  printf("英文修正 %s：通過 %d，失敗 %d\n", A(mode).c_str(), good, bad); fflush(stdout); ExitProcess(UINT(bad != 0));
}
