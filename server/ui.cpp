#include "app.h"
#include "../engine/symbols.h"
#include <objidl.h>
#include <algorithm>
#include <cmath>
using std::max; using std::min;
#include <gdiplus.h>
using namespace Gdiplus;

static HWND gGhost, gPanel, gEn; static ULONG_PTR gTok; static RECT gEnHit[2]; static bool gEnOn = false, gEnAsk = false; static UINT(WINAPI* pDpiMon)(HMONITOR, int, UINT*, UINT*);
static const wchar_t* FONT = L"Microsoft JhengHei UI";
static std::vector<RECT> gRows, gTabs;              // 點擊區：候選字或符號；分類標籤（選字窗則是「全部」）
static COLORREF gBg = CLR_INVALID; static ULONGLONG gBgAt = 0; static RECT gBgRc{};

static LRESULT CALLBACK panelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (m == WM_LBUTTONDOWN) {
    POINT p{short(LOWORD(l)), short(HIWORD(l))};
    if (h == gEn) { if (!gEnAsk) PostMessageW(g.main, WM_APP_EN, 2, 0); for (int i = 0; i < 2; i++) if (gEnAsk && PtInRect(&gEnHit[i], p)) PostMessageW(g.main, WM_APP_EN, WPARAM(i + 1), 0); return 0; }
    std::lock_guard<std::recursive_mutex> k(g.mx); auto c = g.active.lock(); if (!c) return 0;
    for (size_t i = 0; i < gTabs.size(); i++) if (PtInRect(&gTabs[i], p)) { if (c->s->view().symCat >= 0) c->s->symbolCategory(int(i)); else c->s->expandCandidates(!c->s->view().candRows); c->seq++; publish(c); return 0; }
    for (size_t i = 0; i < gRows.size(); i++) if (PtInRect(&gRows[i], p)) { clientPick(c, int(i), GetKeyState(VK_SHIFT) < 0); break; }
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
  gEn = CreateWindowExW(ex, L"ShunShouPanel", L"ShunShouEnglish", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g.inst, nullptr);
  return gGhost && gPanel && gEn;
}
void uiShutdown() { DestroyWindow(gGhost); DestroyWindow(gPanel); DestroyWindow(gEn); GdiplusShutdown(gTok); }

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
  if (below) { GraphicsPath p; rounded(p, 1.f, 1.f, float(W - 3), float(H - 3), float(6 * k)); c.gr->FillPath(&bb, &p); Pen pen(line, 1); c.gr->DrawPath(&pen, &p); } else c.gr->FillRectangle(&bb, 0, 0, W, H);
  SolidBrush tb(fg), gb(tag); float px = below ? float(6 * k) : 0, py = (H - z.Height) / 2; c.gr->DrawString(s.c_str(), int(s.size()), &f, PointF(px, py), StringFormat::GenericTypographic(), &tb);
  SizeF ts = measure(L"Tab", sf); float tx = px + z.Width + float(5 * k), th = ts.Height + 1, ty = (H - th) / 2; { GraphicsPath p; rounded(p, tx, ty, ts.Width + float(7 * k), th, float(3 * k)); Pen pen(tag, 1); c.gr->DrawPath(&pen, &p); } c.gr->DrawString(L"Tab", 3, &sf, PointF(tx + float(3.5 * k), ty + 0.5f), StringFormat::GenericTypographic(), &gb);
  c.show(gGhost, x, y);
}

static void drawPanel(const UiState& u, bool ghostBelow) {
  POINT pt{u.caret.left, u.caret.bottom}; double k = dpiAt(pt); float fs = float(g.cfg.fontPx * k); bool dark = darkMode();
  Color bg = dark ? Color(255, 43, 43, 46) : Color(255, 252, 252, 253), fg = dark ? Color(255, 238, 238, 238) : Color(255, 28, 28, 30), sub = dark ? Color(255, 160, 160, 165) : Color(255, 120, 120, 126), line = dark ? Color(255, 80, 80, 84) : Color(255, 208, 208, 214), sel = dark ? Color(255, 62, 78, 112) : Color(255, 218, 230, 252);
  FontFamily fam(FONT); const FontFamily* ff = fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(); Font f(ff, fs, FontStyleRegular, UnitPixel), sf(ff, fs * 0.7f, FontStyleRegular, UnitPixel);
  gRows.clear(); gTabs.clear(); MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi); float pad = float(6 * k);
  int W, H; std::unique_ptr<Canvas> c;
  if (u.modeTip && !u.v.candOpen && u.v.preedit.empty()) {
    std::wstring t = u.v.chinese ? L"中" : L"英"; W = H = int(fs * 1.9f); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(u.v.chinese ? fg : Color(255, 60, 120, 220)); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(6 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp); SizeF z = measure(t, f); c->gr->DrawString(t.c_str(), 1, &f, PointF((W - z.Width) / 2, (H - z.Height) / 2), StringFormat::GenericTypographic(), &tb);
  } else if (u.v.symCat >= 0) {                      // 全頁符號表
    const std::u16string& txt = ss::symText(u.v.symCat); const std::vector<ss::SymRow> rows = ss::symRows(u.v.symCat); const auto& cats = ss::symCats(); const StringFormat* tf = StringFormat::GenericTypographic();
    const float cell = fs * 1.62f, rowH = fs * 1.62f, labW = measure(L"單位數學", sf).Width + pad * 1.6f, tabH = fs * 1.55f; Font bf(ff, fs * 0.78f, FontStyleRegular, UnitPixel);
    std::vector<std::wstring> tab; float tw = 0; for (size_t i = 0; i < cats.size(); i++) { tab.push_back(std::to_wstring(i + 1) + L" " + U2W(cats[i].name)); tw += measure(tab.back(), bf).Width + pad * 2.4f; }
    const std::wstring tip = L"1～9 換分類　←→↑↓ 選　Enter 輸入　Shift＋Enter 連續輸入　Esc 關閉"; W = int(max(max(labW + cell * ss::SYM_COLS, tw), measure(tip, sf).Width) + pad * 2) + 2; H = int(tabH + rowH * float(rows.size()) + fs * 1.2f + pad * 1.6f);
    c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub), hb(sel); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(7 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp);
    float x = pad; for (size_t i = 0; i < tab.size(); i++) { const SizeF z = measure(tab[i], bf); const float w = z.Width + pad * 2.f; if (int(i) == u.v.symCat) { GraphicsPath q; rounded(q, x, pad * 0.6f, w, tabH - pad * 0.7f, float(4 * k)); c->gr->FillPath(&hb, &q); } c->gr->DrawString(tab[i].c_str(), int(tab[i].size()), &bf, PointF(x + pad, (tabH - z.Height) / 2 + pad * 0.2f), tf, int(i) == u.v.symCat ? &tb : &sb); gTabs.push_back({LONG(x), 0, LONG(x + w), LONG(tabH)}); x += w + pad * 0.4f; }
    c->gr->DrawLine(&p, pad, tabH + pad * 0.2f, float(W) - pad, tabH + pad * 0.2f);
    for (size_t r = 0; r < rows.size(); r++) {
      const float y = tabH + pad * 0.6f + rowH * float(r); const std::wstring lb = U2W(rows[r].label); if (!lb.empty()) c->gr->DrawString(lb.c_str(), int(lb.size()), &sf, PointF(pad, y + (rowH - measure(lb, sf).Height) / 2), tf, &sb);
      for (int q = 0; q < rows[r].count; q++) { const int i = rows[r].start + q; const float cx = pad + labW + cell * float(q); if (i == u.v.symSel) { GraphicsPath g2; rounded(g2, cx + 1, y + 1, cell - 2, rowH - 2, float(4 * k)); c->gr->FillPath(&hb, &g2); } const wchar_t t[2] = {wchar_t(txt[size_t(i)]), 0}; const SizeF z = measure(t, f); c->gr->DrawString(t, 1, &f, PointF(cx + (cell - z.Width) / 2, y + (rowH - z.Height) / 2), tf, &tb); gRows.push_back({LONG(cx), LONG(y), LONG(cx + cell), LONG(y + rowH)}); }
    }
    c->gr->DrawString(tip.c_str(), int(tip.size()), &sf, PointF(pad, float(H) - fs * 1.15f), tf, &sb);
  } else if (u.v.candOpen && u.v.candRows) {          // 全頁選字：由上而下、再往右；數字鍵選目前這一欄
    const StringFormat* tf = StringFormat::GenericTypographic(); const float rowH = fs * 1.62f, numW = fs * 1.05f, gap = pad * 1.7f; const int R = u.v.candRows; std::vector<std::wstring> it; std::vector<float> cw; for (size_t i = 0; i < u.v.cands.size(); i++) { it.push_back(U2W(u.v.cands[i])); if (i % size_t(R) == 0) cw.push_back(0); cw.back() = max(cw.back(), measure(it.back(), f).Width); }
    const int col = u.v.candSel / R; wchar_t ft[96]; swprintf(ft, 96, L"共 %d 個", u.v.candTotal); std::wstring tip = ft; if (u.v.candPages > 1) { swprintf(ft, 96, L"　第 %d/%d 頁（PgDn）", u.v.candPage + 1, u.v.candPages); tip += ft; } tip += L"　←→↑↓ 選　Enter 確定";
    float w = pad; for (float q : cw) w += q + gap; w += numW; W = int(max(w + pad, measure(tip, sf).Width + pad * 2)) + 2; H = int(rowH * float(min(R, int(it.size()))) + fs * 1.2f + pad); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub), hb(sel); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(7 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp);
    float x = pad; for (int q = 0; q < int(cw.size()); q++) {
      const bool on = q == col; const float full = cw[size_t(q)] + gap + (on ? numW : 0);
      for (int r = 0; r < R && q * R + r < int(it.size()); r++) {
        const int i = q * R + r; const float y = pad / 2 + rowH * float(r); if (i == u.v.candSel) { GraphicsPath g2; rounded(g2, x, y, full - pad * 0.3f, rowH - 1, float(4 * k)); c->gr->FillPath(&hb, &g2); }
        if (on) { wchar_t n[4]; swprintf(n, 4, L"%d", r + 1); c->gr->DrawString(n, -1, &sf, PointF(x + pad * 0.6f, y + (rowH - measure(n, sf).Height) / 2), tf, &sb); }
        c->gr->DrawString(it[size_t(i)].c_str(), int(it[size_t(i)].size()), &f, PointF(x + pad * 0.7f + (on ? numW : 0), y + (rowH - measure(it[size_t(i)], f).Height) / 2), tf, &tb); gRows.push_back({LONG(x), LONG(y), LONG(x + full), LONG(y + rowH)});
      }
      x += full;
    }
    c->gr->DrawString(tip.c_str(), int(tip.size()), &sf, PointF(pad, float(H) - fs * 1.12f), tf, &sb);
  } else if (u.v.candOpen) {
    float rowH = fs * 1.62f, numW = fs * 1.05f, mw = 0; std::vector<std::wstring> it; for (auto& s : u.v.cands) { it.push_back(U2W(s)); mw = max(mw, measure(it.back(), f).Width); }
    wchar_t ft[64]; swprintf(ft, 64, L"%d/%d", u.v.candPage + 1, max(1, u.v.candPages)); std::wstring tip = std::wstring(ft) + (u.v.candPages > 1 ? L"　→ 全部" : L"　↑↓ 選"); float fw = measure(tip, sf).Width;
    W = int(max(mw + numW + pad * 3, fw + pad * 2) + 2); H = int(rowH * float(it.size()) + fs * 1.2f + pad); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub), hb(sel); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(7 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp);
    for (size_t i = 0; i < it.size(); i++) { float y = pad / 2 + rowH * float(i); if (int(i) == u.v.candSel) { GraphicsPath q; rounded(q, pad / 2, y, float(W) - pad, rowH - 1, float(4 * k)); c->gr->FillPath(&hb, &q); } wchar_t n[4]; swprintf(n, 4, L"%d", int(i + 1)); SizeF z = measure(it[i], f), nz = measure(n, sf); c->gr->DrawString(n, -1, &sf, PointF(pad, y + (rowH - nz.Height) / 2), StringFormat::GenericTypographic(), &sb); c->gr->DrawString(it[i].c_str(), int(it[i].size()), &f, PointF(pad + numW, y + (rowH - z.Height) / 2), StringFormat::GenericTypographic(), &tb); RECT r{0, LONG(y), W, LONG(y + rowH)}; gRows.push_back(r); }
    c->gr->DrawString(tip.c_str(), int(tip.size()), &sf, PointF(pad, float(H) - fs * 1.12f), StringFormat::GenericTypographic(), &sb); if (u.v.candPages > 1) gTabs.push_back({0, LONG(float(H) - fs * 1.2f), W, H});
  } else {
    std::vector<std::wstring> it; for (auto& s : u.v.hints) it.push_back(U2W(s)); std::wstring lead = L"↓"; float x = pad + measure(lead, sf).Width + pad, tw = x; Font hf(ff, fs * 0.86f, FontStyleRegular, UnitPixel); for (auto& s : it) tw += measure(s, hf).Width + pad * 1.6f;
    W = int(tw + pad * 0.4f); H = int(fs * 1.55f); c.reset(new Canvas(W, H)); SolidBrush b(bg), tb(fg), sb(sub); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(6 * k)); c->gr->FillPath(&b, &gp); c->gr->DrawPath(&p, &gp); SizeF lz = measure(lead, sf); c->gr->DrawString(lead.c_str(), 1, &sf, PointF(pad, (H - lz.Height) / 2), StringFormat::GenericTypographic(), &sb);
    for (auto& s : it) { SizeF z = measure(s, hf); c->gr->DrawString(s.c_str(), int(s.size()), &hf, PointF(x, (H - z.Height) / 2), StringFormat::GenericTypographic(), &tb); x += z.Width + pad * 1.6f; }
  }
  int x = u.caret.left, y = u.caret.bottom + int(4 * k) + (ghostBelow ? int(g.cfg.fontPx * 2.1 * k) : 0);
  if (x + W > mi.rcWork.right) x = mi.rcWork.right - W;
  if (x < mi.rcWork.left) x = mi.rcWork.left;
  if (y + H > mi.rcWork.bottom) y = u.caret.top - H - int(4 * k);
  if (y < mi.rcWork.top) y = mi.rcWork.top;
  c->show(gPanel, x, y);
}

// ---------------- 英文修正的預覽 ----------------
struct Piece { std::wstring t; float w; bool mark, space; };
typedef std::vector<Piece> Row;
static bool wide(char16_t c) { return c >= 0x2E80 && !(c >= 0xD800 && c < 0xE000); }
// 自動換行：英文整個字一起換，中文逐字換；mk＝哪些字要標色
static std::vector<Row> wrapText(const std::u16string& s, const std::vector<uint8_t>& mk, const Font& f, float width) {
  std::vector<Row> rows(1); float x = 0; const float sp = max(1.f, measure(L"a a", f).Width - measure(L"aa", f).Width); auto on = [&](size_t i) { return i < mk.size() && mk[i]; };
  auto add = [&](const std::wstring& t, float w, bool m, bool space) { rows.back().push_back({t, w, m, space}); x += w; }; auto next = [&] { rows.emplace_back(); x = 0; };
  for (size_t i = 0; i < s.size();) {
    const char16_t c = s[i]; size_t j = i + 1;
    if (c == '\r' || c == '\n') { i += c == '\r' && j < s.size() && s[j] == '\n' ? 2 : 1; next(); continue; }
    if (c <= ' ' || c == 0xA0) { while (j < s.size() && (s[j] == ' ' || s[j] == '\t' || s[j] == 0xA0)) j++; add(L" ", sp * float(j - i) * (c == '\t' ? 4 : 1), i && on(i - 1) && on(j), true); i = j; continue; }
    if (!wide(c)) while (j < s.size() && s[j] > ' ' && s[j] != 0xA0 && !wide(s[j])) j++;
    Row u; float uw = 0; for (size_t a = i; a < j;) { size_t b = a + 1; while (b < j && on(b) == on(a)) b++; std::wstring t = U2W(s.substr(a, b - a)); const float w = measure(t, f).Width; u.push_back({t, w, on(a), false}); uw += w; a = b; }
    if (x > 0 && x + uw > width) next();
    if (uw <= width) for (auto& p : u) add(p.t, p.w, p.mark, false);
    else for (size_t a = i; a < j; a++) { std::wstring t = U2W(s.substr(a, s[a] >= 0xD800 && s[a] < 0xDC00 && a + 1 < j ? 2 : 1)); const float w = measure(t, f).Width; if (x > 0 && x + w > width) next(); add(t, w, on(a), false); a += t.size() - 1; }      // 很長的網址：逐字拆
    i = j;
  }
  return rows;
}
// 太長時只留有改的那幾行，其餘以 ⋯ 代表
static std::vector<Row> shorten(const std::vector<Row>& r, size_t most, const Font& f) {
  if (r.size() <= most) return r;
  auto has = [](const Row& x) { for (auto& p : x) if (p.mark) return true; return false; }; bool any = false; for (auto& x : r) any = any || has(x);
  std::vector<Row> o; bool gap = false; const Row dots{{L"⋯", measure(L"⋯", f).Width, false, false}};
  for (size_t i = 0; i < r.size(); i++) { if (any ? !has(r[i]) : i >= most) { gap = true; continue; } if (o.size() + 1 >= most) { gap = true; break; } if (gap) { o.push_back(dots); gap = false; } o.push_back(r[i]); }
  if (gap) o.push_back(dots);
  return o;
}
bool uiEnglishHit(POINT p) { RECT r; return gEnOn && GetWindowRect(gEn, &r) && PtInRect(&r, p); }
void uiEnglish(const EnView* v, const RECT& at) {
  const bool was = gEnOn; gEnOn = v != nullptr; gEnAsk = v && v->ask; if (!v) { ShowWindow(gEn, SW_HIDE); if (was) uiUpdate(); return; }
  if (!was) { ShowWindow(gGhost, SW_HIDE); ShowWindow(gPanel, SW_HIDE); }
  POINT pt{at.left, at.bottom}; const double k = dpiAt(pt); const bool dark = darkMode(); MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi); const RECT wk = mi.rcWork;
  float fs = float(min(24, max(15, g.cfg.fontPx)) * k); const float pad = float(12 * k), K = float(k); FontFamily fam(FONT); const FontFamily* ff = fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(); const StringFormat* tf = StringFormat::GenericTypographic();
  const Color bg = dark ? Color(255, 43, 43, 46) : Color(255, 252, 252, 253), fg = dark ? Color(255, 238, 238, 238) : Color(255, 28, 28, 30), sub = dark ? Color(255, 165, 165, 172) : Color(255, 104, 104, 112), line = dark ? Color(255, 84, 84, 90) : Color(255, 200, 200, 208);
  const Color good = dark ? Color(255, 126, 224, 160) : Color(255, 11, 112, 54), goodBg = dark ? Color(255, 32, 66, 46) : Color(255, 216, 244, 226), bad = dark ? Color(255, 255, 160, 150) : Color(255, 176, 38, 28);
  struct Block { std::wstring tag; std::vector<Row> rows; int kind; float size; };                                   // kind 0 一般 1 新的（綠） 2 原本（紅色劃線）
  std::vector<Block> bl; const float maxW = min(float(700 * k), float(wk.right - wk.left) * 0.62f); float tagW = 0;
  { Font f(ff, fs, FontStyleRegular, UnitPixel), sf(ff, fs * 0.84f, FontStyleRegular, UnitPixel), gf(ff, fs * 0.72f, FontStyleRegular, UnitPixel);
    if (v->ask) tagW = measure(L"修改後", gf).Width + pad;
    const float w = maxW - pad * 2 - tagW; const std::vector<uint8_t> no; const size_t room = size_t(max(6.0, (wk.bottom - wk.top) * 0.55 / (fs * 1.5)));
    if (v->ask) { bl.push_back({L"修改後", shorten(wrapText(v->fixed, v->diff.b, f, w), max(size_t(3), room / 2), f), 1, 1.f}); bl.push_back({L"原本", shorten(wrapText(v->orig, v->diff.a, sf, w), max(size_t(2), room / 3), sf), 2, 0.84f}); }
    else bl.push_back({L"", wrapText(W2U(v->msg), no, sf, w), 0, 0.84f});
    if (!v->zh.empty()) bl.push_back({v->ask ? L"意思" : L"", shorten(wrapText(v->ask ? v->zh : u"意思：" + v->zh, no, sf, w), 4, sf), 0, 0.84f}); }
  float cw = 0, H0 = pad; for (auto& b : bl) { for (auto& r : b.rows) { float w = 0, vis = 0; for (auto& p : r) { w += p.w; if (!p.space) vis = w; } cw = max(cw, vis); } H0 += float(b.rows.size()) * fs * b.size * 1.5f + float(8 * k); }
  Font kf(ff, fs * 0.72f, FontStyleRegular, UnitPixel); struct Btn { std::vector<std::wstring> caps; std::wstring act; } bt[2] = {{{}, L"採用"}, {{L"Esc"}, L"不要"}}; wchar_t cnt[40]; swprintf(cnt, 40, L"改了 %d 處", v->diff.n);
  if (v->tab) bt[0].caps.push_back(L"Tab");
  if (v->enter) bt[0].caps.push_back(L"Enter");
  if (bt[0].caps.empty()) bt[0].caps.push_back(L"按這裡");          // 按鍵被其他程式占用時，還可以用滑鼠
  float foot = 0; for (auto& q : bt) { for (auto& t : q.caps) foot += measure(t, kf).Width + float(17 * k); foot += measure(q.act, kf).Width + float(19 * k); } const float cntW = measure(cnt, kf).Width;
  const float footH = v->ask ? fs * 1.75f : 0; if (v->ask) cw = max(cw + tagW, foot + cntW); const int W = int(cw + pad * 2) + 2, H = int(H0 + footH + pad * 0.6f);
  Canvas c(W, H); { SolidBrush b(bg); Pen p(line, 1); GraphicsPath gp; rounded(gp, 1.f, 1.f, float(W - 3), float(H - 3), float(8 * k)); c.gr->FillPath(&b, &gp); c.gr->DrawPath(&p, &gp); }
  SolidBrush ink(fg), dim(sub), gB(good), gBg(goodBg), rB(bad); float y = pad;
  for (auto& b : bl) {
    const float z = fs * b.size, lh = z * 1.5f; Font f(ff, z, FontStyleRegular, UnitPixel), gf(ff, fs * 0.72f, FontStyleRegular, UnitPixel); const float th = measure(L"國g", f).Height;
    if (!b.tag.empty()) c.gr->DrawString(b.tag.c_str(), int(b.tag.size()), &gf, PointF(pad, y + (lh - measure(L"國", gf).Height) / 2), tf, &dim);
    for (auto& r : b.rows) {
      float x = pad + tagW;
      for (auto& p : r) {
        const float ty = y + (lh - th) / 2;
        if (p.mark && b.kind == 1) c.gr->FillRectangle(&gBg, x - (p.space ? 0 : K), y + lh * 0.08f, p.w + (p.space ? 0 : 2 * K), lh * 0.84f);
        if (!p.space) c.gr->DrawString(p.t.c_str(), int(p.t.size()), &f, PointF(x, ty), tf, p.mark ? (b.kind == 1 ? &gB : &rB) : b.kind == 2 ? &dim : &ink);
        if (p.mark && b.kind == 2) { Pen q(bad, max(1.f, 1.4f * K)); c.gr->DrawLine(&q, x, y + lh * 0.54f, x + p.w, y + lh * 0.54f); }
        x += p.w;
      }
      y += lh;
    }
    y += float(8 * k);
  }
  if (v->ask) {
    Pen q(line, 1); c.gr->DrawLine(&q, pad, y, float(W) - pad, y); float x = pad; const float h = fs * 1.15f, ky = y + (footH - h) / 2 + float(2 * k);
    const float ty = ky + (h - measure(L"國g", kf).Height) / 2;
    for (int i = 0; i < 2; i++) {
      const float x0 = x; for (auto& t : bt[i].caps) {
        const float w = measure(t, kf).Width + float(12 * k); GraphicsPath gp; rounded(gp, x, ky, w, h, float(4 * k)); Pen e(i ? sub : good, 1.2f * K); if (!i) c.gr->FillPath(&gBg, &gp); c.gr->DrawPath(&e, &gp);
        c.gr->DrawString(t.c_str(), int(t.size()), &kf, PointF(x + float(6 * k), ty), tf, i ? &dim : &gB); x += w + float(5 * k);
      }
      c.gr->DrawString(bt[i].act.c_str(), int(bt[i].act.size()), &kf, PointF(x, ty), tf, &ink); x += measure(bt[i].act, kf).Width; gEnHit[i] = {LONG(x0 - 4 * k), LONG(y), LONG(x + 6 * k), LONG(H)}; x += float(19 * k);
    }
    c.gr->DrawString(cnt, int(wcslen(cnt)), &kf, PointF(float(W) - pad - cntW, ky + (h - measure(L"國g", kf).Height) / 2), tf, &dim);
  }
  // 放在游標下方；放不下就放上方，不要蓋住正在看的那一行
  int x = int(at.left - (v->ask ? 24 * k : 6 * k)), yy = at.bottom + int(7 * k); RECT fr{}; const HWND fw = GetForegroundWindow(); const POINT cp{at.left, at.top};
  if (fw && GetWindowRect(fw, &fr) && PtInRect(&fr, cp) && x + W > fr.right - int(10 * k)) x = max(int(fr.left + 10 * k), int(fr.right - 10 * k) - W);      // 盡量留在使用中的視窗裡，離原文近一點
  if (x + W > wk.right - 4) x = wk.right - 4 - W; if (x < wk.left + 4) x = wk.left + 4;
  if (yy + H > wk.bottom && at.top - H - int(7 * k) >= wk.top) yy = at.top - H - int(7 * k); else if (yy + H > wk.bottom) yy = max(int(wk.top), int(wk.bottom) - H);
  c.show(gEn, x, yy);
}

void uiUpdate() {
  UiState u; { std::lock_guard<std::recursive_mutex> l(g.mx); u = g.ui; }
  if (u.modeTip && GetTickCount64() - u.modeTip > 900) u.modeTip = 0;
  if (u.visible && !u.caretOk) { GUITHREADINFO gi{}; gi.cbSize = sizeof gi; if (GetGUIThreadInfo(0, &gi) && gi.hwndCaret) { RECT r = gi.rcCaret; MapWindowPoints(gi.hwndCaret, nullptr, (POINT*)&r, 2); if (r.bottom > r.top) { u.caret = r; u.caretOk = true; } } }
  if (!u.caretOk && u.visible) {                       // 真的拿不到游標：放在使用中視窗底部中央
    HWND w = GetForegroundWindow(); RECT r; if (w && GetWindowRect(w, &r)) { u.caret.left = (r.left + r.right) / 2 - 80; u.caret.right = u.caret.left; u.caret.top = r.bottom - 90; u.caret.bottom = r.bottom - 66; }
  }
  if (gEnOn && !u.v.candOpen) return;                  // 英文預覽顯示時，不疊其他提示
  bool ghost = u.visible && !u.v.ghost.empty() && !u.v.candOpen; bool hints = u.visible && !u.v.hints.empty() && !u.v.candOpen;
  bool panel = u.visible && (u.v.candOpen || hints || (u.modeTip && u.v.preedit.empty()));
  if (ghost) drawGhost(u); else ShowWindow(gGhost, SW_HIDE);
  if (panel) drawPanel(u, ghost && g.cfg.ghostStyle == 1); else ShowWindow(gPanel, SW_HIDE);
}
