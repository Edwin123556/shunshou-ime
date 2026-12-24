#include "app.h"
#include "resource.h"
#include <commctrl.h>
static HWND gDlg; static std::atomic<bool> gCancel{false}; static std::atomic<bool> gBusy{false};

static std::string txt(HWND h, int id) { wchar_t b[1024]; GetDlgItemTextW(h, id, b, 1024); std::wstring w = b; size_t a = w.find_first_not_of(L" \t\r\n"), e = w.find_last_not_of(L" \t\r\n"); return a == std::wstring::npos ? "" : W2A(w.substr(a, e - a + 1)); }
static void combo(HWND h, int id, std::initializer_list<const wchar_t*> v, int sel) { for (auto* s : v) SendDlgItemMessageW(h, id, CB_ADDSTRING, 0, LPARAM(s)); SendDlgItemMessageW(h, id, CB_SETCURSEL, WPARAM(sel), 0); }
static int sel(HWND h, int id) { int i = int(SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0)); return i < 0 ? 0 : i; }
static void chk(HWND h, int id, bool v) { CheckDlgButton(h, id, v ? BST_CHECKED : BST_UNCHECKED); }
static bool on(HWND h, int id) { return IsDlgButtonChecked(h, id) == BST_CHECKED; }
static const int FONTS[] = {14, 16, 18, 21, 25, 30}; static const int DELAYS[] = {150, 280, 500, 900};

static void collect(HWND h, Config* c) {
  c->engine = sel(h, IDC_ENGINE); c->claudeKey = txt(h, IDC_CKEY); c->geminiKey = txt(h, IDC_GKEY); c->localUrl = txt(h, IDC_LURL); c->localModel = txt(h, IDC_LMODEL); while (!c->localUrl.empty() && c->localUrl.back() == '/') c->localUrl.pop_back();
  double cap = atof(txt(h, IDC_CAP).c_str()); c->capUsd = cap < 0 ? 0 : cap > 100000 ? 100000 : cap; c->delayMs = DELAYS[sel(h, IDC_DELAY) & 3];
  auto& s = c->s; s.aiCorrect = on(h, IDC_AICOR); s.aiGhost = on(h, IDC_AIGHOST); s.afterCommit = on(h, IDC_AFTER); c->sendBefore = on(h, IDC_BEFORE); s.layout = sel(h, IDC_LAYOUT) == 1 ? ss::LAYOUT_ETEN : ss::LAYOUT_DACHEN;
  s.fuzzyTone = on(h, IDC_FTONE); s.fuzzyEn = on(h, IDC_FEN); s.fuzzyZh = on(h, IDC_FZH); s.hintBar = on(h, IDC_HINT); s.jumpEnd = on(h, IDC_JUMP); s.candFull = on(h, IDC_CFULL); s.learn = on(h, IDC_LEARN); s.ghostLocal = on(h, IDC_GLOCAL); s.fixTypos = on(h, IDC_FIX); s.msPunct = on(h, IDC_MSP); s.autoPunct = on(h, IDC_AUTOP); c->fontPx = FONTS[sel(h, IDC_FONTPX) % 6]; c->ghostStyle = sel(h, IDC_GSTYLE); c->enKey = sel(h, IDC_ENKEY) & 3;
}
static DWORD WINAPI speed(void* p) { Config* c = (Config*)p; std::wstring* r = new std::wstring(A2W(aiSpeedTest(*c, &gCancel))); std::wstring o; for (wchar_t ch : *r) { if (ch == L'\n') o += L'\r'; o += ch; } *r = o; delete c; gBusy = false; if (!gDlg || !PostMessageW(gDlg, WM_APP_SPEED, 0, LPARAM(r))) delete r; return 0; }

static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_INITDIALOG: {
      gDlg = h; Config c; { std::lock_guard<std::recursive_mutex> k(g.mx); c = g.cfg; }
      SendMessageW(h, WM_SETICON, ICON_BIG, LPARAM(LoadIconW(g.inst, MAKEINTRESOURCEW(IDI_APP))));
      combo(h, IDC_ENGINE, {L"自動（Claude 優先，Gemini 備援）", L"只用 Claude", L"只用 Gemini 免費額度", L"本機模型（Ollama／LM Studio）", L"關閉（完全離線）"}, c.engine);
      SetDlgItemTextW(h, IDC_CKEY, A2W(c.claudeKey).c_str()); SetDlgItemTextW(h, IDC_GKEY, A2W(c.geminiKey).c_str()); SetDlgItemTextW(h, IDC_LURL, A2W(c.localUrl).c_str()); SetDlgItemTextW(h, IDC_LMODEL, A2W(c.localModel).c_str());
      wchar_t b[64]; swprintf(b, 64, L"%g", c.capUsd); SetDlgItemTextW(h, IDC_CAP, b); int d = 1; for (int i = 0; i < 4; i++) if (DELAYS[i] == c.delayMs) d = i; combo(h, IDC_DELAY, {L"很快（停 0.15 秒就問，較花錢）", L"快（0.28 秒，建議）", L"普通（0.5 秒）", L"省（0.9 秒）"}, d);
      chk(h, IDC_AICOR, c.s.aiCorrect); chk(h, IDC_AIGHOST, c.s.aiGhost); chk(h, IDC_AFTER, c.s.afterCommit); chk(h, IDC_BEFORE, c.sendBefore); combo(h, IDC_LAYOUT, {L"大千（標準）", L"倚天"}, c.s.layout);
      chk(h, IDC_FTONE, c.s.fuzzyTone); chk(h, IDC_FEN, c.s.fuzzyEn); chk(h, IDC_FZH, c.s.fuzzyZh); chk(h, IDC_HINT, c.s.hintBar); chk(h, IDC_JUMP, c.s.jumpEnd); chk(h, IDC_CFULL, c.s.candFull); chk(h, IDC_LEARN, c.s.learn); chk(h, IDC_GLOCAL, c.s.ghostLocal); chk(h, IDC_FIX, c.s.fixTypos); chk(h, IDC_MSP, c.s.msPunct); chk(h, IDC_AUTOP, c.s.autoPunct);
      int f = 2; for (int i = 0; i < 6; i++) if (FONTS[i] == c.fontPx) f = i; combo(h, IDC_FONTPX, {L"小", L"稍小", L"中", L"大", L"特大", L"最大"}, f); combo(h, IDC_GSTYLE, {L"接在游標後面", L"游標下方小框"}, c.ghostStyle); combo(h, IDC_ENKEY, {EN_KEYS[0], EN_KEYS[1], EN_KEYS[2], EN_KEYS[3]}, c.enKey);
      SetDlgItemTextW(h, IDC_STATUS, aiStatus().c_str()); SetTimer(h, 1, 1000, nullptr); return TRUE; }
    case WM_TIMER: SetDlgItemTextW(h, IDC_STATUS, aiStatus().c_str()); return TRUE;
    case WM_APP_SPEED: { std::wstring* s = (std::wstring*)l; SetDlgItemTextW(h, IDC_RESULT, s->c_str()); delete s; EnableWindow(GetDlgItem(h, IDC_SPEED), TRUE); return TRUE; }
    case WM_COMMAND:
      if ((LOWORD(w) == IDC_CKEY || LOWORD(w) == IDC_GKEY) && HIWORD(w) == EN_CHANGE && sel(h, IDC_ENGINE) == ENG_OFF && txt(h, LOWORD(w)).size() > 15) SendDlgItemMessageW(h, IDC_ENGINE, CB_SETCURSEL, ENG_AUTO, 0);
      switch (LOWORD(w)) {
        case IDC_SPEED: if (!gBusy) { Config* c = new Config; { std::lock_guard<std::recursive_mutex> k(g.mx); *c = g.cfg; } collect(h, c); gBusy = true; gCancel = false; SetDlgItemTextW(h, IDC_RESULT, L"測試中，約需 10～30 秒…"); EnableWindow(GetDlgItem(h, IDC_SPEED), FALSE); HANDLE t = CreateThread(nullptr, 0, speed, c, 0, nullptr); if (t) CloseHandle(t); } return TRUE;
        case IDC_PHRASES: showPhrases(h); return TRUE;
        case IDC_CLEAR: if (MessageBoxW(h, L"要清除所有學過的詞、選字偏好和常打的句子嗎？\n這個動作無法復原。", L"順手注音", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) { { std::lock_guard<std::recursive_mutex> k(g.mx); g.user->clear(); } saveUser(true); } return TRUE;
        case IDOK: { { std::lock_guard<std::recursive_mutex> k(g.mx); collect(h, &g.cfg); } saveConfig(); aiReset(); if (!enRegister()) MessageBoxW(h, L"這個英文修正快捷鍵已經被其他程式用掉了，請換一個。", L"順手注音", MB_ICONINFORMATION); EndDialog(h, 1); return TRUE; }
        case IDCANCEL: EndDialog(h, 0); return TRUE;
      }
      break;
    case WM_DESTROY: gCancel = true; gDlg = nullptr; return TRUE;
  }
  return FALSE;
}

// 固定常用語：代號 → 內容
static HWND gPhr; typedef std::vector<std::pair<std::wstring, std::wstring>> PList; static PList gList;
static std::wstring wtxt(HWND h, int id) { std::vector<wchar_t> b(4096); GetDlgItemTextW(h, id, b.data(), int(b.size())); std::wstring w = b.data(); for (wchar_t& c : w) if (c < 0x20) c = L' '; size_t a = w.find_first_not_of(L" \u3000"), e = w.find_last_not_of(L" \u3000"); return a == std::wstring::npos ? L"" : w.substr(a, e - a + 1); }
static void fill(HWND h, int pick) {
  SendDlgItemMessageW(h, IDC_PLIST, LB_RESETCONTENT, 0, 0); for (auto& p : gList) SendDlgItemMessageW(h, IDC_PLIST, LB_ADDSTRING, 0, LPARAM((p.first + L"\t" + p.second).c_str()));
  if (pick >= 0) SendDlgItemMessageW(h, IDC_PLIST, LB_SETCURSEL, WPARAM(pick), 0);
}
static bool put(HWND h, bool quiet) {               // 把兩個欄位的內容放進清單。回傳可不可以繼續
  const std::wstring k = wtxt(h, IDC_PKEY), t = wtxt(h, IDC_PTEXT);
  if (quiet && (k.empty() || t.empty())) return (k.empty() && t.empty()) || MessageBoxW(h, L"代號和內容只填了一半，這一筆不會存。要繼續嗎？", L"順手注音", MB_YESNO | MB_ICONQUESTION) == IDYES;
  const wchar_t* bad = k.size() < 2 || k.size() > 8 ? L"代號請用 2 到 8 個字，例如「地址」、「我的電話」。" : k.find(L' ') != std::wstring::npos ? L"代號中間不能有空白。" : t.empty() ? L"請填入內容。" : t.size() > 500 ? L"內容最多 500 個字。" : nullptr;
  if (bad) { MessageBoxW(h, bad, L"順手注音", MB_ICONINFORMATION); return false; }
  int at = -1; for (size_t i = 0; i < gList.size(); i++) if (gList[i].first == k) at = int(i);
  if (at < 0 && gList.size() >= 200) { MessageBoxW(h, L"最多 200 筆。", L"順手注音", MB_ICONINFORMATION); return false; }
  if (at < 0) { gList.push_back({k, t}); at = int(gList.size()) - 1; } else gList[size_t(at)].second = t;
  fill(h, at); return true;
}
static INT_PTR CALLBACK phrProc(HWND h, UINT m, WPARAM w, LPARAM) {
  switch (m) {
    case WM_INITDIALOG: {
      gPhr = h; gList.clear(); { std::lock_guard<std::recursive_mutex> k(g.mx); for (auto& p : g.cfg.s.phrases) gList.push_back({U2W(p.first), U2W(p.second)}); }
      SendMessageW(h, WM_SETICON, ICON_BIG, LPARAM(LoadIconW(g.inst, MAKEINTRESOURCEW(IDI_APP)))); int tab = 60; SendDlgItemMessageW(h, IDC_PLIST, LB_SETTABSTOPS, 1, LPARAM(&tab));
      SendDlgItemMessageW(h, IDC_PKEY, EM_LIMITTEXT, 8, 0); SendDlgItemMessageW(h, IDC_PTEXT, EM_LIMITTEXT, 500, 0); fill(h, -1);
      if (gList.empty()) SetDlgItemTextW(h, IDC_PKEY, L"地址"); SetFocus(GetDlgItem(h, gList.empty() ? IDC_PTEXT : IDC_PKEY)); return FALSE; }
    case WM_COMMAND: {
      const int i = int(SendDlgItemMessageW(h, IDC_PLIST, LB_GETCURSEL, 0, 0));
      switch (LOWORD(w)) {
        case IDC_PLIST: if (HIWORD(w) == LBN_SELCHANGE && i >= 0 && i < int(gList.size())) { SetDlgItemTextW(h, IDC_PKEY, gList[size_t(i)].first.c_str()); SetDlgItemTextW(h, IDC_PTEXT, gList[size_t(i)].second.c_str()); } return TRUE;
        case IDC_PADD: if (put(h, false)) { SetDlgItemTextW(h, IDC_PKEY, L""); SetDlgItemTextW(h, IDC_PTEXT, L""); SetFocus(GetDlgItem(h, IDC_PKEY)); } return TRUE;
        case IDC_PDEL: if (i >= 0 && i < int(gList.size())) { gList.erase(gList.begin() + i); SetDlgItemTextW(h, IDC_PKEY, L""); SetDlgItemTextW(h, IDC_PTEXT, L""); fill(h, -1); } else MessageBoxW(h, L"請先在上面的清單點一筆。", L"順手注音", MB_ICONINFORMATION); return TRUE;
        case IDOK: {
          if (!put(h, true)) return TRUE;               // 忘了按「新增／更新」就直接儲存，也一起存
          { std::lock_guard<std::recursive_mutex> k(g.mx); g.cfg.s.phrases.clear(); for (auto& p : gList) g.cfg.s.phrases.push_back({W2U(p.first), W2U(p.second)}); }
          if (!savePhrases()) { MessageBoxW(h, L"存檔失敗，請再試一次。", L"順手注音", MB_ICONERROR); return TRUE; }
          EndDialog(h, 1); return TRUE; }
        case IDCANCEL: EndDialog(h, 0); return TRUE;
      }
      break; }
    case WM_DESTROY: gPhr = nullptr; gList.clear(); return TRUE;
  }
  return FALSE;
}
void showPhrases(HWND parent) { if (gPhr) { SetForegroundWindow(gPhr); return; } DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_PHR), parent ? parent : gDlg, phrProc, 0); }
void showSettings(HWND parent) { if (gDlg) { SetForegroundWindow(gDlg); return; } DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_SET), parent, proc, 0); }
