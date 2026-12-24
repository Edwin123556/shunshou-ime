#include "app.h"
#include "resource.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
App g;
static UINT gTaskbar; static bool gZh = true;
static const UINT T_SAVE = 1, T_TIP = 2, T_TRAY = 3, T_WAIT = 4;

static void tray(DWORD op) {
  NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = g.main; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_APP_TRAY; n.hIcon = LoadIconW(g.inst, MAKEINTRESOURCEW(IDI_APP));
  std::wstring t = L"順手注音 " APP_VERSION L"\n" + aiStatus(); wcsncpy(n.szTip, t.c_str(), 127); Shell_NotifyIconW(op, &n);
}
static void notice(const wchar_t* title, const wchar_t* text) { NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = g.main; n.uID = 1; n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_INFO; wcsncpy(n.szInfoTitle, title, 63); wcsncpy(n.szInfo, text, 255); Shell_NotifyIconW(NIM_MODIFY, &n); }
static void menu() {
  HMENU m = CreatePopupMenu(); bool ai, learn, ghost; int ek; { std::lock_guard<std::recursive_mutex> l(g.mx); ai = g.cfg.engine != ENG_OFF; learn = g.cfg.s.learn; ghost = g.cfg.s.aiGhost || g.cfg.s.ghostLocal; ek = g.cfg.enKey & 3; }
  AppendMenuW(m, MF_STRING, IDM_SETTINGS, L"設定…"); AppendMenuW(m, MF_STRING, IDM_PHRASES, L"固定常用語（地址、電話…）"); AppendMenuW(m, MF_STRING, IDM_TRYOUT, L"試打視窗"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING | (ai ? MF_CHECKED : 0), IDM_AI, L"AI 校正"); AppendMenuW(m, MF_STRING | (ghost ? MF_CHECKED : 0), IDM_GHOST, L"灰字預測（按 Tab 接受）"); AppendMenuW(m, MF_STRING | (learn ? MF_CHECKED : 0), IDM_LEARN, L"記住我的用字"); AppendMenuW(m, MF_STRING, IDM_COPY, L"複製最近打的注音（回報錯字用）"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  if (ek < 3) { AppendMenuW(m, MF_STRING | MF_GRAYED, 0, (std::wstring(L"修英文：打完按 ") + EN_KEYS[ek]).c_str()); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); }
  AppendMenuW(m, MF_STRING, IDM_EXIT, L"結束（輸入法會暫停）");
  SetMenuDefaultItem(m, IDM_SETTINGS, FALSE); POINT p; GetCursorPos(&p); SetForegroundWindow(g.main); TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, g.main, nullptr); PostMessageW(g.main, WM_NULL, 0, 0); DestroyMenu(m);
}
static void setPaused(DWORD v) { RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\ShunShou", L"Paused", REG_DWORD, &v, sizeof v); }
static void command(int id) {
  switch (id) {
    case IDM_SETTINGS: showSettings(nullptr); break; case IDM_PHRASES: showPhrases(nullptr); break; case IDM_TRYOUT: showTryout(false); break;
    case IDM_AI: { bool need; { std::lock_guard<std::recursive_mutex> l(g.mx); if (g.cfg.engine != ENG_OFF) { g.cfg.engine = ENG_OFF; need = false; } else { g.cfg.engine = ENG_AUTO; need = !aiEnabled(); if (need) g.cfg.engine = ENG_OFF; } } if (need) showSettings(nullptr); else { saveConfig(); aiReset(); } break; }
    case IDM_GHOST: { { std::lock_guard<std::recursive_mutex> l(g.mx); auto& s = g.cfg.s; const bool on = !(s.aiGhost || s.ghostLocal); s.aiGhost = s.ghostLocal = on; if (!on) s.afterCommit = false; } saveConfig(); break; }
    case IDM_LEARN: { { std::lock_guard<std::recursive_mutex> l(g.mx); g.cfg.s.learn = !g.cfg.s.learn; } saveConfig(); break; }
    case IDM_COPY: { std::string t; { std::lock_guard<std::recursive_mutex> l(g.mx); for (auto& s : g.recent) t += s + "\r\n"; } if (t.empty()) t = "（還沒有紀錄）"; std::wstring w = A2W(t);
      if (OpenClipboard(g.main)) { EmptyClipboard(); HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * 2); if (h) { memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * 2); GlobalUnlock(h); if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h); } CloseClipboard(); } break; }
    case IDM_EXIT: setPaused(1); DestroyWindow(g.main); break;
  }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == gTaskbar && gTaskbar) { tray(NIM_ADD); return 0; }
  switch (m) {
    case WM_APP_UI: uiUpdate(); { bool tip; { std::lock_guard<std::recursive_mutex> k(g.mx); tip = g.ui.modeTip != 0; } if (tip) SetTimer(h, T_TIP, 950, nullptr); } return 0;
    case WM_APP_WAIT: SetTimer(h, T_WAIT, 70, nullptr); return 0;
    case WM_HOTKEY: enHotkey(int(w)); return 0;
    case WM_APP_EN: enMessage(w, l); return 0;
    case WM_RENDERFORMAT: enRender(UINT(w)); return 0;
    case WM_RENDERALLFORMATS: enRenderAll(); return 0;
    case WM_APP_TRAY: if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU) menu(); else if (LOWORD(l) == WM_LBUTTONDBLCLK) showSettings(nullptr); return 0;
    case WM_TIMER: if (w == T_ENGLISH) enTick(); else if (w == T_SAVE) { saveUser(false); saveUsage(); } else if (w == T_TIP) { KillTimer(h, T_TIP); { std::lock_guard<std::recursive_mutex> k(g.mx); g.ui.modeTip = 0; auto c = g.active.lock(); if (c) c->modeTip = 0; if (c) publish(c); } uiUpdate(); } else if (w == T_TRAY) tray(NIM_MODIFY); else if (w == T_WAIT) { KillTimer(h, T_WAIT); std::lock_guard<std::recursive_mutex> k(g.mx); auto c = g.active.lock(); if (c && c->uiWait) { if (!c->caretState) c->caretState = 2; publish(c); } } return 0;
    case WM_COPYDATA: { auto* c = (COPYDATASTRUCT*)l; if (c->dwData == 0x5353) { int id = c->cbData >= 4 ? *(int*)c->lpData : 0; PostMessageW(h, WM_COMMAND, WPARAM(id), 0); return TRUE; } return FALSE; }
    case WM_COMMAND: command(LOWORD(w)); return 0;
    case WM_ENDSESSION: if (w) { saveUser(false); saveUsage(); } return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: enStop(); tray(NIM_DELETE); PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
// 將輸入法加入／移出目前使用者的語言清單
static bool enableProfile(bool en) {
  HMODULE d = LoadLibraryW(L"input.dll"); if (!d) return false;
  auto f = (BOOL(WINAPI*)(LPCWSTR, DWORD))(void*)GetProcAddress(d, "InstallLayoutOrTip"); if (!f) return false;
  return f(L"0404:" SS_CLSID_STR SS_PROFILE_STR, en ? 0 : 1) != 0;
}
// 更新包裝在使用者自己的資料夾，不動原本安裝的檔案；兩份同時存在時由較新的那份執行
static std::wstring exeOf(DWORD pid) { std::wstring r; HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (p) { std::vector<wchar_t> b(4096); DWORD n = DWORD(b.size()); if (QueryFullProcessImageNameW(p, 0, b.data(), &n)) r.assign(b.data(), n); CloseHandle(p); } return r; }
static ULONGLONG fileVer(const std::wstring& f) {
  DWORD z = 0, n = f.empty() ? 0 : GetFileVersionInfoSizeW(f.c_str(), &z); if (!n) return 0;
  std::vector<BYTE> b(n); VS_FIXEDFILEINFO* v = nullptr; UINT k = 0; if (!GetFileVersionInfoW(f.c_str(), 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&v, &k) || !v) return 0;
  return (ULONGLONG(v->dwFileVersionMS) << 32) | v->dwFileVersionLS;
}
// 安裝程式（以管理者身分）呼叫：移除時使用中的檔案會排定「下次開機刪除」；還沒重開機就重裝的話，要取消這些排程，免得新檔案被刪掉。只動自己資料夾的項目
static int unpend() {
  std::wstring dir = exeOf(GetCurrentProcessId()); dir = L"\\??\\" + dir.substr(0, dir.rfind(L'\\') + 1);
  HKEY k; const wchar_t* V = L"PendingFileRenameOperations"; if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager", 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &k)) return 1;
  DWORD t = 0, n = 0; std::vector<wchar_t> b; if (RegQueryValueExW(k, V, nullptr, &t, nullptr, &n) || t != REG_MULTI_SZ || n < 4) { RegCloseKey(k); return 0; }
  b.resize(n / 2 + 2); if (RegQueryValueExW(k, V, nullptr, &t, (BYTE*)b.data(), &n)) { RegCloseKey(k); return 1; }
  std::vector<std::wstring> s; for (size_t i = 0, e = n / 2; i < e;) { std::wstring x(b.data() + i, wcsnlen(b.data() + i, e - i)); i += x.size() + 1; s.push_back(x); }
  std::vector<wchar_t> o; bool cut = false;                             // 內容是「來源、目的」一對一對；目的空白＝刪除
  for (size_t i = 0; i + 1 < s.size() && !s[i].empty(); i += 2) {
    const bool mine = s[i].size() > dir.size() && _wcsnicmp(s[i].c_str(), dir.c_str(), dir.size()) == 0 && s[i].find(L".old") == std::wstring::npos && !(s[i].size() > 4 && _wcsicmp(s[i].c_str() + s[i].size() - 4, L".tmp") == 0);
    if (mine) { cut = true; continue; }
    for (size_t j = i; j < i + 2; j++) { o.insert(o.end(), s[j].begin(), s[j].end()); o.push_back(0); }
  }
  if (cut) { if (o.empty()) RegDeleteValueW(k, V); else { o.push_back(0); RegSetValueExW(k, V, 0, REG_MULTI_SZ, (const BYTE*)o.data(), DWORD(o.size() * 2)); } }
  RegCloseKey(k); return 0;
}
// 請執行中的那一份存檔結束，並等它真的結束；太久沒反應就直接結束它（同一個使用者的程式）
static bool askQuit(HWND w, DWORD pid, HANDLE mx, bool force) {
  HANDLE p = pid ? OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid) : nullptr; int q = IDM_EXIT; COPYDATASTRUCT c{0x5353, sizeof q, &q}; DWORD_PTR r;
  if (w) SendMessageTimeoutW(w, WM_COPYDATA, 0, LPARAM(&c), SMTO_ABORTIFHUNG, 3000, &r);
  if (p) { if (WaitForSingleObject(p, 12000) != WAIT_OBJECT_0 && force) { TerminateProcess(p, 0); WaitForSingleObject(p, 3000); } CloseHandle(p); }
  const DWORD k = WaitForSingleObject(mx, p ? 1500 : 6000); return k == WAIT_OBJECT_0 || k == WAIT_ABANDONED;
}
// 打字要即時反應：不讓系統把背景程式降速（Windows 11 的省電節流），優先順序略高於一般程式
static void beResponsive() {
  SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
  struct { ULONG version, controlMask, stateMask; } t = {1, 1, 0};      // PROCESS_POWER_THROTTLING_EXECUTION_SPEED：關閉節流
  if (auto f = (BOOL(WINAPI*)(HANDLE, int, LPVOID, DWORD))(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation")) f(GetCurrentProcess(), 4, &t, sizeof t);
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmd, int) {
  g.inst = inst; std::wstring a = cmd ? cmd : L""; auto has = [&](const wchar_t* s) { return a.find(s) != std::wstring::npos; };
  if (has(L"/enable")) enableProfile(true);
  if (has(L"/disable")) { enableProfile(false); return 0; }
  if (has(L"/unpend")) return unpend();
  if (auto f = (BOOL(WINAPI*)(HANDLE))(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f(HANDLE(-4));
  int id = has(L"/settings") ? IDM_SETTINGS : has(L"/phrases") ? IDM_PHRASES : has(L"/quit") ? IDM_EXIT : (has(L"/background") || has(L"/enable")) && !has(L"/firstrun") ? 0 : IDM_TRYOUT;
  if (id == IDM_EXIT) setPaused(1);
  HANDLE mx = CreateMutexW(nullptr, TRUE, L"Local\\ShunShouIME.Server");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {                         // 已在執行：把指令交給它
    HWND w = nullptr; for (int i = 0; i < 30 && !w; i++) { w = FindWindowW(L"ShunShouMain", nullptr); if (!w) Sleep(100); }
    DWORD other = 0; if (w) GetWindowThreadProcessId(w, &other);
    const std::wstring me = exeOf(GetCurrentProcessId()), it = exeOf(other); const ULONGLONG vm = fileVer(me), vi = fileVer(it);
    const bool portable = GetFileAttributesW((me.substr(0, me.rfind(L'\\')) + L"\\portable.txt").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (id != IDM_EXIT && !portable && vi && vm > vi) {                  // 對方比較舊：請它存檔結束，由這一份接手
      if (askQuit(w, other, mx, true)) goto run;
      setPaused(0); return 0;
    }
    if (id == IDM_EXIT) { askQuit(w, other, mx, false); return 0; }
    if (w && id) { DWORD pid; GetWindowThreadProcessId(w, &pid); AllowSetForegroundWindow(pid); COPYDATASTRUCT c{0x5353, sizeof id, &id}; DWORD_PTR r; SendMessageTimeoutW(w, WM_COPYDATA, 0, LPARAM(&c), SMTO_ABORTIFHUNG, 3000, &r); }
    return 0;
  }
  if (id == IDM_EXIT) return 0;
run:
  setPaused(0); beResponsive();
  wchar_t b[MAX_PATH * 4]; GetModuleFileNameW(nullptr, b, MAX_PATH * 4); g.dir = b; g.dir = g.dir.substr(0, g.dir.rfind(L'\\'));
  g.portable = GetFileAttributesW((g.dir + L"\\portable.txt").c_str()) != INVALID_FILE_ATTRIBUTES;
  if (g.portable) g.dataDir = g.dir + L"\\data"; else { wchar_t p[MAX_PATH]; if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, p))) wcscpy(p, g.dir.c_str()); g.dataDir = std::wstring(p) + L"\\ShunShou"; }
  CreateDirectoryW(g.dataDir.c_str(), nullptr);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
  g.model.reset(new ss::Model); std::string err;
  if (!g.model->open(W2A(g.dir + L"\\model.dat").c_str(), &err)) { MessageBoxW(nullptr, (L"找不到或無法讀取詞庫檔 model.dat。\n請重新安裝順手注音。\n\n" + A2W(err)).c_str(), L"順手注音", MB_ICONERROR); return 1; }
  touchModel(); g.user.reset(new ss::UserModel(*g.model)); loadConfig(); loadPhrases(); loadUser();
  WNDCLASSW c{}; c.hInstance = inst; c.lpfnWndProc = proc; c.lpszClassName = L"ShunShouMain"; RegisterClassW(&c);
  g.main = CreateWindowExW(0, L"ShunShouMain", L"ShunShou", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr); if (!g.main) return 1;
  gTaskbar = RegisterWindowMessageW(L"TaskbarCreated"); uiInit(); ipcStart(); aiStart(); tray(NIM_ADD); if (!enRegister()) notice(L"英文修正的快捷鍵被其他程式用掉了", L"請到「設定」換一個，例如 Ctrl + Alt + G。");
  SetTimer(g.main, T_SAVE, 60000, nullptr); SetTimer(g.main, T_TRAY, 5000, nullptr);
  if (id) PostMessageW(g.main, WM_COMMAND, WPARAM(id), 0);
  MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
  saveUser(false); saveUsage(); aiStop(); ipcStop(); uiShutdown(); (void)gZh;
  ReleaseMutex(mx); ExitProcess(0);
}
