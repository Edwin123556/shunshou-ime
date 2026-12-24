#include "app.h"
#include <objidl.h>
#include <algorithm>
using std::max; using std::min;
#include <gdiplus.h>
#include <windowsx.h>
#include "../common/keymap.h"
#include "resource.h"
using namespace Gdiplus;
// 試打視窗：不必安裝輸入法就能測試引擎、灰字與 AI
static HWND gWin; static std::shared_ptr<Client> gC; static std::wstring gText; static bool gShift; static ULONGLONG gShiftAt; static UINT gKeys, gDone, gChars;

static double scale(HWND h) { static UINT(WINAPI * f)(HWND) = (UINT(WINAPI*)(HWND))(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"); UINT d = f ? f(h) : 0; if (!d) { HDC c = GetDC(h); d = UINT(GetDeviceCaps(c, LOGPIXELSX)); ReleaseDC(h, c); } return d / 96.0; }

static void paint(HWND h) {
  PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); double k = scale(h);
  HDC md = CreateCompatibleDC(dc); HBITMAP bm = CreateCompatibleBitmap(dc, max(1, int(rc.right)), max(1, int(rc.bottom))); HGDIOBJ ob = SelectObject(md, bm);
  RECT caret{};
  { Graphics gr(md); gr.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit); gr.SetSmoothingMode(SmoothingModeAntiAlias); gr.Clear(Color(255, 246, 247, 250));
    FontFamily fam(L"Microsoft JhengHei UI"); const FontFamily* ff = fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(); float fs = float(24 * k), ss_ = float(14 * k), m = float(22 * k);
    Font f(ff, fs, FontStyleRegular, UnitPixel), sf(ff, ss_, FontStyleRegular, UnitPixel), bf(ff, float(15 * k), FontStyleBold, UnitPixel); SolidBrush ink(Color(255, 30, 30, 34)), sub(Color(255, 96, 98, 108)), acc(Color(255, 92, 72, 190)), white(Color(255, 255, 255, 255)); const StringFormat* tf = StringFormat::GenericTypographic();
    int ek; { std::lock_guard<std::recursive_mutex> l(g.mx); ek = g.cfg.enKey & 3; }
    const std::wstring en = ek < 3 ? std::wstring(L"英文：打完按 ") + EN_KEYS[ek] + L"，先看改完的樣子，再按 Tab 採用、Esc 不要（中英夾雜、還沒送出時直接按 Tab）" : L"英文：中英夾雜、還沒送出時按 Tab，先看改完的樣子，再按 Tab 採用、Esc 不要";
    const wchar_t* L[] = {L"注音不必照順序打；按錯鍵會依整句自動修正（有底線，Ctrl+Z 還原）；也可以只打聲母（ㄅㄏㄧㄙ → 不好意思）", L"一句打完按空白會補標點　Enter 送出　Shift 切換中／英　Esc 清除　↓ 選字　↑ 跳到最可疑的字", L"標點：Ctrl＋符號＝全形（，。？），Shift＋符號＝半形（> < ?），或先按 ` 再按符號", en.c_str()};
    float y = m; for (auto* s : L) { gr.DrawString(s, -1, &sf, PointF(m, y), tf, &sub); y += ss_ * 1.55f; } y += float(6 * k);
    float bx = m, by = y, bw = float(rc.right) - m * 2, bh = float(rc.bottom) - y - float(64 * k); gr.FillRectangle(&white, bx, by, bw, bh); Pen pen(Color(255, 206, 208, 216), 1); gr.DrawRectangle(&pen, bx, by, bw, bh);
    std::wstring pre, all; std::vector<uint8_t> at; int cr; { std::lock_guard<std::recursive_mutex> l(g.mx); const ss::View& v = gC->s->view(); pre = U2W(v.preedit); at = v.attr; cr = v.caret; }
    all = gText + pre; size_t base = gText.size(); float x = bx + float(12 * k), ty = by + float(12 * k), lh = fs * 1.6f, right = bx + bw - float(14 * k); size_t vis = 0;
    // 由後往前決定可見起點（只顯示最後幾行）
    { std::vector<size_t> starts{0}; float cx = x; for (size_t i = 0; i < all.size(); i++) { if (all[i] == '\n') { starts.push_back(i + 1); cx = x; continue; } RectF r; gr.MeasureString(&all[i], 1, &f, PointF(0, 0), tf, &r); float w = all[i] == ' ' ? fs * 0.3f : r.Width; if (cx + w > right) { starts.push_back(i); cx = x; } cx += w; } size_t rows = size_t(max(1.f, (bh - float(20 * k)) / lh)); if (starts.size() > rows) vis = starts[starts.size() - rows]; }
    float cx = x, cy = ty; auto setCaret = [&]() { caret.left = caret.right = LONG(cx); caret.top = LONG(cy); caret.bottom = LONG(cy + fs * 1.25f); };
    for (size_t i = vis; i <= all.size(); i++) {
      if (i == base + size_t(cr)) setCaret();
      if (i == all.size()) break;
      if (all[i] == '\n') { cx = x; cy += lh; continue; }
      RectF r; gr.MeasureString(&all[i], 1, &f, PointF(0, 0), tf, &r); float w = all[i] == ' ' ? fs * 0.3f : r.Width; if (cx + w > right) { cx = x; cy += lh; if (i == base + size_t(cr)) setCaret(); }
      uint8_t a = i >= base ? at[i - base] : 0; if (i >= base) { SolidBrush hb(a == ss::AT_FOCUS ? Color(255, 214, 226, 252) : a == ss::AT_AI ? Color(255, 236, 230, 252) : Color(0, 0, 0, 0)); gr.FillRectangle(&hb, cx, cy, w, fs * 1.3f); Pen u(a == ss::AT_AI ? Color(255, 124, 92, 214) : Color(255, 120, 124, 136), 1); if (a != ss::AT_AI) u.SetDashStyle(DashStyleDot); gr.DrawLine(&u, cx, cy + fs * 1.34f, cx + w, cy + fs * 1.34f); }
      gr.DrawString(&all[i], 1, &f, PointF(cx, cy), tf, a == ss::AT_RAW ? &sub : &ink); cx += w;
    }
    Pen cp(Color(255, 30, 30, 34), max(1.f, float(k))); if (caret.bottom) gr.DrawLine(&cp, float(caret.left), float(caret.top), float(caret.left), float(caret.bottom));
    wchar_t st[256]; bool zh; { std::lock_guard<std::recursive_mutex> l(g.mx); zh = gC->s->chinese(); } if (gChars) swprintf(st, 256, L"%ls　平均每字 %.2f 鍵　", zh ? L"中文" : L"英文", double(gDone) / gChars); else swprintf(st, 256, L"%ls　", zh ? L"中文" : L"英文");
    std::wstring s = std::wstring(st) + aiStatus(); gr.DrawString(s.c_str(), -1, &sf, PointF(m, float(rc.bottom) - float(38 * k)), tf, &sub); }
  BitBlt(dc, 0, 0, rc.right, rc.bottom, md, 0, 0, SRCCOPY); SelectObject(md, ob); DeleteObject(bm); DeleteDC(md); EndPaint(h, &ps);
  static RECT last{}; RECT sr = caret; MapWindowPoints(h, nullptr, (POINT*)&sr, 2); { std::lock_guard<std::recursive_mutex> l(g.mx); if (gC->focused && (!EqualRect(&sr, &last) || gC->caretState != 1)) { last = sr; clientCaret(gC, sr, caret.bottom != 0); } }
}
static void layout(HWND h) { double k = scale(h); RECT rc; GetClientRect(h, &rc); int w = int(96 * k), ht = int(32 * k), y = rc.bottom - int(46 * k); int ids[] = {IDC_TRY_SET, IDC_TRY_CLEAR}; int x = rc.right - int(22 * k); for (int id : ids) { x -= w; MoveWindow(GetDlgItem(h, id), x, y, w, ht, TRUE); x -= int(8 * k); } static HFONT f; if (f) DeleteObject(f); f = CreateFontW(-int(14 * k), 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft JhengHei UI"); for (int id : ids) SendDlgItemMessageW(h, id, WM_SETFONT, WPARAM(f), TRUE); }

static bool keyDown(HWND h, UINT vk) {
  bool sh = GetKeyState(VK_SHIFT) < 0, ct = GetKeyState(VK_CONTROL) < 0, al = GetKeyState(VK_MENU) < 0, ca = GetKeyState(VK_CAPITAL) & 1, np;
  if (vk == VK_SHIFT) { if (!gShift) { gShift = true; gShiftAt = GetTickCount64(); } return true; }
  gShift = false; if (vk == VK_CONTROL || vk == VK_MENU) return false;
  ss::KeyInput k; k.vk = int(vk); k.ch = char16_t(SsVkToChar(vk, sh, ca, &np)); k.numpad = np; k.shift = sh; k.ctrl = ct; k.alt = al; k.caps = ca;
  if (!gText.empty() || true) { std::lock_guard<std::recursive_mutex> l(g.mx); if (!gC->s->composing()) gC->s->setBefore(W2U(gText)); }
  Reply r = clientKey(gC, k); if (r.eaten) gKeys++;
  for (char16_t c : r.commit) if (ss::isHan(c)) gChars++;
  if (!r.commit.empty()) gDone = gKeys;                    // 送出時才結算，打到一半不計
  gText += U2W(r.commit);
  if (!r.eaten && !ct && !al) { if (vk == VK_RETURN) gText += L'\n'; else if (vk == VK_BACK) { if (!gText.empty()) gText.pop_back(); } else if (k.ch >= 0x20) gText += wchar_t(k.ch); }
  if (gText.size() > 4000) gText.erase(0, gText.size() - 3000);
  InvalidateRect(h, nullptr, FALSE); return true;
}
void tryoutInsert(const std::wstring& t) { if (!gWin || t.empty()) return; gText += t; InvalidateRect(gWin, nullptr, FALSE); }
// 英文修正：試打視窗的最後一行（沒有選取功能）
HWND tryoutWindow() { return gWin; }
std::wstring tryoutLine(RECT* at) { std::lock_guard<std::recursive_mutex> l(g.mx); if (gC && at) *at = gC->caret; const size_t p = gText.rfind(L'\n'); return p == std::wstring::npos ? gText : gText.substr(p + 1); }
bool tryoutReplace(const std::wstring& was, const std::wstring& now) {
  if (!gWin || tryoutLine(nullptr) != was) return false;
  std::lock_guard<std::recursive_mutex> l(g.mx); gText.replace(gText.size() - was.size(), was.size(), now); InvalidateRect(gWin, nullptr, FALSE); return true;
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_CREATE: CreateWindowW(L"BUTTON", L"設定…", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, HMENU(IDC_TRY_SET), g.inst, nullptr); CreateWindowW(L"BUTTON", L"清空", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, HMENU(IDC_TRY_CLEAR), g.inst, nullptr); layout(h); SetTimer(h, 1, 100, nullptr); return 0;
    case WM_SIZE: layout(h); InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_MOVE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(h); return 0;
    case WM_TIMER: { static uint32_t seen = 0; static int n = 0; uint32_t s; { std::lock_guard<std::recursive_mutex> k(g.mx); s = gC->seq; } if (s != seen || ++n > 10) { seen = s; n = 0; InvalidateRect(h, nullptr, FALSE); } return 0; }
    case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE) { SetFocus(h); clientFocus(gC, true); } else clientFocus(gC, false); InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_SETFOCUS: clientFocus(gC, true); return 0;
    case WM_LBUTTONDOWN: SetFocus(h); return 0;
    case WM_KEYDOWN: if (keyDown(h, UINT(w))) return 0; break;
    case WM_KEYUP: if (w == VK_SHIFT && gShift) { gShift = false; if (GetTickCount64() - gShiftAt < 600) { std::u16string t; clientToggle(gC, &t); gText += U2W(t); InvalidateRect(h, nullptr, FALSE); } return 0; } break;
    case WM_CHAR: case WM_DEADCHAR: return 0;
    case WM_COMMAND: if (LOWORD(w) == IDC_TRY_SET) { showSettings(h); SetFocus(h); } else if (LOWORD(w) == IDC_TRY_CLEAR) { gText.clear(); gKeys = gDone = gChars = 0; { std::lock_guard<std::recursive_mutex> k(g.mx); gC->s->reset(); gC->s->forgetContext(); gC->seq++; publish(gC); } SetFocus(h); InvalidateRect(h, nullptr, FALSE); } return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = POINT{620, 380}; return 0;
    case WM_DESTROY: KillTimer(h, 1); dropClient(gC); gC.reset(); gWin = nullptr; if (g.portable) PostMessageW(g.main, WM_CLOSE, 0, 0); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
void showTryout(bool) {
  if (gWin) { ShowWindow(gWin, SW_SHOWNORMAL); SetForegroundWindow(gWin); return; }
  WNDCLASSW c{}; c.style = CS_HREDRAW | CS_VREDRAW; c.hInstance = g.inst; c.hCursor = LoadCursor(nullptr, IDC_IBEAM); c.hIcon = LoadIconW(g.inst, MAKEINTRESOURCEW(IDI_APP)); c.lpfnWndProc = proc; c.lpszClassName = L"ShunShouTry"; RegisterClassW(&c);
  gC = newClient(L"", true); HDC d = GetDC(nullptr); double k = GetDeviceCaps(d, LOGPIXELSX) / 96.0; ReleaseDC(nullptr, d);
  gWin = CreateWindowExW(0, L"ShunShouTry", L"順手注音 " APP_VERSION L" — 試打", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, int(860 * k), int(520 * k), nullptr, nullptr, g.inst, nullptr);
  HMODULE im = LoadLibraryW(L"imm32.dll"); if (im) { auto f = (HANDLE(WINAPI*)(HWND, HANDLE))(void*)GetProcAddress(im, "ImmAssociateContext"); if (f) f(gWin, nullptr); }   // 關掉其他輸入法，避免互搶按鍵
  ShowWindow(gWin, SW_SHOWNORMAL); SetForegroundWindow(gWin); SetFocus(gWin);
}
