#include "app.h"
#include <objidl.h>
#include <algorithm>
#include <cmath>
using std::max; using std::min;
#include <gdiplus.h>
using namespace Gdiplus;

static HWND gGhost, gPanel; static ULONG_PTR gTok; static UINT(WINAPI* pDpiMon)(HMONITOR, int, UINT*, UINT*);
static const wchar_t* FONT = L"Microsoft JhengHei UI";
static std::vector<RECT> gRows;                     // 候選列點擊區
static COLORREF gBg = CLR_INVALID; static ULONGLONG gBgAt = 0; static RECT gBgRc{};

static LRESULT CALLBACK panelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (m == WM_LBUTTONDOWN) {
    POINT p{short(LOWORD(l)), short(HIWORD(l))};
    for (size_t i = 0; i < gRows.size(); i++) if (PtInRect(&gRows[i], p)) { std::lock_guard<std::recursive_mutex> k(g.mx); auto c = g.active.lock(); if (c) { std::u16string t; c->s->selectCandidate(int(i), &t); c->seq++; publish(c); } break; }
    return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
int uiScale(HWND) { return 96; }
static double dpiAt(POINT p) {
  HMONITOR m = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST); UINT x = 96, y = 96;
  if (pDpiMon && SUCCEEDED(pDpiMon(m, 0, &x, &y)) && x) return x / 96.0;
  HDC d = GetDC(nullptr); x = UINT(GetDeviceCaps(d, LOGPIXELSX)); ReleaseDC(nullptr, d); return x / 96.0;
}
bool uiInit() {
  GdiplusStartupInput in; GdiplusStartup(&gTok, &in, nullptr);
  HMODULE sh = LoadLibraryW(L"shcore.dll"); if (sh) pDpiMon = (UINT(WINAPI*)(HMONITOR, int, UINT*, UINT*))(void*)GetProcAddress(sh, "GetDpiForMonitor");
  WNDCLASSW c{}; c.hInstance = g.inst; c.hCursor = LoadCursor(nullptr, IDC_ARROW); c.lpfnWndProc = panelProc; c.lpszClassName = L"ShunShouPanel"; RegisterClassW(&c);
  DWORD ex = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  gGhost = CreateWindowExW(ex | WS_EX_TRANSPARENT, L"ShunShouPanel", L"ShunShouGhost", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g.inst, nullptr);
  gPanel = CreateWindowExW(ex, L"ShunShouPanel", L"ShunShouPanel", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g.inst, nullptr);
  return gGhost && gPanel;
}
void uiShutdown() { DestroyWindow(gGhost); DestroyWindow(gPanel); GdiplusShutdown(gTok); }

struct Canvas {                                      // 32 位元半透明畫布 → UpdateLayeredWindow
  HDC dc; HBITMAP bmp; HGDIOBJ old; void* bits; int w, h; Bitmap* b; Graphics* gr;
  Canvas(int W, int H) : w(W), h(H) { BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; dc = CreateCompatibleDC(nullptr); bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); old = SelectObject(dc, bmp); b = new Bitmap(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits); gr = new Graphics(b); gr->SetSmoothingMode(SmoothingModeAntiAlias); gr->SetTextRenderingHint(TextRenderingHintAntiAliasGridFit); gr->Clear(Color(0, 0, 0, 0)); }
  ~Canvas() { delete gr; delete b; SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
  void show(HWND win, int x, int y) { gr->Flush(FlushIntentionSync); POINT s{0, 0}, d{x, y}; SIZE z{w, h}; BLENDFUNCTION f{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}; UpdateLayeredWindow(win, nullptr, &d, &z, dc, &s, 0, &f, ULW_ALPHA); SetWindowPos(win, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER); }
};
static SizeF measure(const std::wstring& t, const Font& f) { HDC d = GetDC(nullptr); SizeF s; { Graphics gr(d); gr.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit); RectF r; gr.MeasureString(t.c_str(), int(t.size()), &f, PointF(0, 0), StringFormat::GenericTypographic(), &r); s = SizeF(r.Width, r.Height); } ReleaseDC(nullptr, d); return s; }
static void rounded(GraphicsPath& p, float x, float y, float w, float h, float r) { p.AddArc(x, y, r * 2, r * 2, 180, 90); p.AddArc(x + w - r * 2, y, r * 2, r * 2, 270, 90); p.AddArc(x + w - r * 2, y + h - r * 2, r * 2, r * 2, 0, 90); p.AddArc(x, y + h - r * 2, r * 2, r * 2, 90, 90); p.CloseFigure(); }
static bool darkMode() { DWORD v = 1, n = sizeof v; RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n); return v == 0; }

static void drawGhost(const UiState& u) {
  // 灰字：貼在游標右側，底色取自游標旁的畫面顏色，看起來像文件裡的灰色提示
  const std::wstring t = U2W(u.v.ghost); POINT pt{u.caret.right, u.caret.top}; double k = dpiAt(pt);
  int ch = max(int(12 * k), int(u.caret.bottom - u.caret.top)); float fs = float(min(ch * 0.74, 40 * k)); if (fs < 12 * k) fs = float(12 * k);
  FontFamily fam(FONT); const FontFamily* ff = fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(); Font f(ff, fs, FontStyleRegular, UnitPixel), sf(ff, max(9.f * float(k), fs * 0.6f), FontStyleRegular, UnitPixel);
  MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
  std::wstring s = t; float tagW = measure(L"Tab", sf).Width + 10 * float(k); SizeF z = measure(s, f);
  float room = float(mi.rcWork.right - pt.x) - tagW - 14 * float(k); bool below = g.cfg.ghostStyle == 1 || room < fs * 4;
  if (below) room = float(mi.rcWork.right - mi.rcWork.left) * 0.8f;
  while (s.size() > 1 && z.Width > room) { s.resize(s.size() - 2); s += L"…"; z = measure(s, f); }
  int W = int(z.Width + tagW + 12 * k), H = below ? int(fs * 1.7f) : ch; int x = pt.x + 1, y = below ? u.caret.bottom + int(4 * k) : u.caret.top;
  if (below) x = min(int(u.caret.left), int(mi.rcWork.right) - W);
  if (below && y + H > mi.rcWork.bottom) y = u.caret.top - H - int(4 * k);
  bool sameLine = gBgRc.top == u.caret.top && gBgRc.bottom == u.caret.bottom && GetTickCount64() - gBgAt < 4000;
  if (!sameLine && !below) {                          // 取樣一次即可，同一行沿用
    ShowWindow(gGhost, SW_HIDE); HDC d = GetDC(nullptr); COLORREF a = GetPixel(d, min(int(pt.x + 6 * k), int(mi.rcMonitor.right) - 1), u.caret.top + 1); ReleaseDC(nullptr, d); gBg = a; gBgAt = GetTickCount64(); gBgRc = u.caret;
  }
  bool dark = darkMode(); COLORREF bg = below ? (dark ? RGB(43, 43, 46) : RGB(252, 252, 253)) : gBg; int al = 255;
  if (bg == CLR_INVALID) { bg = dark ? RGB(32, 32, 32) : RGB(255, 255, 255); al = 235; }
  int lum = (GetRValue(bg) * 299 + GetGValue(bg) * 587 + GetBValue(bg) * 114) / 1000; auto mix = [&](int c, double q) { return BYTE(c + ((lum > 128 ? 0 : 255) - c) * q); };
  Color fg(255, mix(GetRValue(bg), 0.46), mix(GetGValue(bg), 0.46), mix(GetBValue(bg), 0.46)), line(255, mix(GetRValue(bg), 0.22), mix(GetGValue(bg), 0.22), mix(GetBValue(bg), 0.22));
  Color tag = u.v.ghostSrc == ss::GHOST_AI ? Color(255, 124, 92, 214) : fg;
  Canvas c(max(1, W), max(1, H)); SolidBrush bb(Color(BYTE(al), GetRValue(bg), GetGValue(bg), GetBValue(bg)));
  if (below) { GraphicsPath p; rounded(p, 0.5f, 0.5f, float(W - 1), float(H - 1), float(6 * k)); c.gr->FillPath(&bb, &p); Pen pen(line, 1); c.gr->DrawPath(&pen, &p); } else c.gr->FillRectangle(&bb, 0, 0, W, H);
  SolidBrush tb(fg), gb(tag); float px = below ? float(6 * k) : 0, py = (H - z.Height) / 2; c.gr->DrawString(s.c_str(), int(s.size()), &f, PointF(px, py), StringFormat::GenericTypographic(), &tb);
  SizeF ts = measure(L"Tab", sf); float tx = px + z.Width + float(5 * k), th = ts.Height + 1, ty = (H - th) / 2; { GraphicsPath p; rounded(p, tx, ty, ts.Width + float(7 * k), th, float(3 * k)); Pen pen(tag, 1); c.gr->DrawPath(&pen, &p); } c.gr->DrawString(L"Tab", 3, &sf, PointF(tx + float(3.5 * k), ty + 0.5f), StringFormat::GenericTypographic(), &gb);
  c.show(gGhost, x, y);
}

static void drawPanel(const UiState& u, bool ghostBelow) {
  POINT pt{u.caret.left, u.caret.bottom}; double k = dpiAt(pt); float fs = float(g.cfg.fontPx * k); bool dark = darkMode();
  Color bg = dark ? Color(255, 43, 43, 46) : Color(255, 252, 252, 253), fg = dark ? Color(255, 238, 238, 238) : Color(255, 28, 28, 30), sub = dark ? Color(255, 160, 160, 165) : Color(255, 120, 120, 126), line = dark ? Color(255, 80, 80, 84) : Color(255, 208, 208, 214), sel = dark ? Color(255, 62, 78, 112) : Color(255, 218, 230, 252);
  FontFamily fam(FONT); const FontFamily* ff = fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(); Font f(ff, fs, FontStyleRegular, UnitPixel), sf(ff, fs * 0.7f, FontStyleRegular, UnitPixel);
  gRows.clear(); MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi); float pad = float(6 * k);
  int W, H; std::unique_ptr<Canvas> c;
  if (u.modeTip && !u.v.candOpen && u.v.preedit.empty()) {
    std::wstring t = u.v.chinese ? L"中" : L"英"; W = H = int(fs * 1.9f); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(u.v.chinese ? fg : Color(255, 60, 120, 220)); Pen p(line, 1); GraphicsPath gp; rounded(gp, 0.5f, 0.5f, float(W - 1), float(H - 1), float(6 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp); SizeF z = measure(t, f); c->gr->DrawString(t.c_str(), 1, &f, PointF((W - z.Width) / 2, (H - z.Height) / 2), StringFormat::GenericTypographic(), &tb);
  } else if (u.v.candOpen) {
    float rowH = fs * 1.62f, numW = fs * 1.05f, mw = 0; std::vector<std::wstring> it; for (auto& s : u.v.cands) { it.push_back(U2W(s)); mw = max(mw, measure(it.back(), f).Width); }
    wchar_t ft[64]; swprintf(ft, 64, L"%d/%d", u.v.candPage + 1, max(1, u.v.candPages)); std::wstring tip = std::wstring(ft) + L"　←→換字 ↑↓選"; float fw = measure(tip, sf).Width;
    W = int(max(mw + numW + pad * 3, fw + pad * 2) + 2); H = int(rowH * float(it.size()) + fs * 1.2f + pad); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub), hb(sel); Pen p(line, 1); GraphicsPath gp; rounded(gp, 0.5f, 0.5f, float(W - 1), float(H - 1), float(7 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp);
    for (size_t i = 0; i < it.size(); i++) { float y = pad / 2 + rowH * float(i); if (int(i) == u.v.candSel) { GraphicsPath q; rounded(q, pad / 2, y, float(W) - pad, rowH - 1, float(4 * k)); c->gr->FillPath(&hb, &q); } wchar_t n[4]; swprintf(n, 4, L"%d", int(i + 1)); SizeF z = measure(it[i], f), nz = measure(n, sf); c->gr->DrawString(n, -1, &sf, PointF(pad, y + (rowH - nz.Height) / 2), StringFormat::GenericTypographic(), &sb); c->gr->DrawString(it[i].c_str(), int(it[i].size()), &f, PointF(pad + numW, y + (rowH - z.Height) / 2), StringFormat::GenericTypographic(), &tb); RECT r{0, LONG(y), W, LONG(y + rowH)}; gRows.push_back(r); }
    c->gr->DrawString(tip.c_str(), int(tip.size()), &sf, PointF(pad, float(H) - fs * 1.12f), StringFormat::GenericTypographic(), &sb);
  } else {
    std::vector<std::wstring> it; for (auto& s : u.v.hints) it.push_back(U2W(s)); std::wstring lead = L"↓"; float x = pad + measure(lead, sf).Width + pad, tw = x; Font hf(ff, fs * 0.86f, FontStyleRegular, UnitPixel); for (auto& s : it) tw += measure(s, hf).Width + pad * 1.6f;
    W = int(tw + pad * 0.4f); H = int(fs * 1.55f); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub); Pen p(line, 1); GraphicsPath gp; rounded(gp, 0.5f, 0.5f, float(W - 1), float(H - 1), float(6 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp); SizeF lz = measure(lead, sf); c->gr->DrawString(lead.c_str(), 1, &sf, PointF(pad, (H - lz.Height) / 2), StringFormat::GenericTypographic(), &sb);
    for (auto& s : it) { SizeF z = measure(s, hf); c->gr->DrawString(s.c_str(), int(s.size()), &hf, PointF(x, (H - z.Height) / 2), StringFormat::GenericTypographic(), &tb); x += z.Width + pad * 1.6f; }
  }
  int x = u.caret.left, y = u.caret.bottom + int(4 * k) + (ghostBelow ? int(g.cfg.fontPx * 2.1 * k) : 0);
  if (x + W > mi.rcWork.right) x = mi.rcWork.right - W;
  if (x < mi.rcWork.left) x = mi.rcWork.left;
  if (y + H > mi.rcWork.bottom) y = u.caret.top - H - int(4 * k);
  if (y < mi.rcWork.top) y = mi.rcWork.top;
  c->show(gPanel, x, y);
}

void uiUpdate() {
  UiState u; { std::lock_guard<std::recursive_mutex> l(g.mx); u = g.ui; }
  if (u.modeTip && GetTickCount64() - u.modeTip > 900) u.modeTip = 0;
  if (u.visible && !u.caretOk) { GUITHREADINFO gi{}; gi.cbSize = sizeof gi; if (GetGUIThreadInfo(0, &gi) && gi.hwndCaret) { RECT r = gi.rcCaret; MapWindowPoints(gi.hwndCaret, nullptr, (POINT*)&r, 2); if (r.bottom > r.top) { u.caret = r; u.caretOk = true; } } }
  if (!u.caretOk && u.visible) {                       // 真的拿不到游標：放在使用中視窗底部中央
    HWND w = GetForegroundWindow(); RECT r; if (w && GetWindowRect(w, &r)) { u.caret.left = (r.left + r.right) / 2 - 80; u.caret.right = u.caret.left; u.caret.top = r.bottom - 90; u.caret.bottom = r.bottom - 66; }
  }
  bool ghost = u.visible && !u.v.ghost.empty() && !u.v.candOpen; bool hints = u.visible && !u.v.hints.empty() && !u.v.candOpen;
  bool panel = u.visible && (u.v.candOpen || hints || (u.modeTip && u.v.preedit.empty()));
  if (ghost) drawGhost(u); else ShowWindow(gGhost, SW_HIDE);
  if (panel) drawPanel(u, ghost && g.cfg.ghostStyle == 1); else ShowWindow(gPanel, SW_HIDE);
}
