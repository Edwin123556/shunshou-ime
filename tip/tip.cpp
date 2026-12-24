// 順手注音 TSF 輸入法本體。只負責：收按鍵 → 問背景程式 → 把組字寫進應用程式。
// 會被載入每一個應用程式，所以：不丟例外、不留執行緒、背景程式沒回應時一律放行按鍵。
#ifndef UNICODE
#define UNICODE
#endif
#include <initguid.h>
#include "tsfx.h"
#include <olectl.h>
#include <new>
#include "../common/ipc.h"
#include "../common/keymap.h"

static HINSTANCE gInst; static LONG gRef = 0;
template <class T> static void rel(T*& p) { if (p) { T* q = p; p = nullptr; q->Release(); } }
static const GUID ATTR_GUID[4] = {
  {0x2d6b5a10, 0x7f0e, 0x4c5a, {0x91, 0x0a, 0x53, 0x53, 0x5a, 0x59, 0x00, 0x01}}, {0x2d6b5a10, 0x7f0e, 0x4c5a, {0x91, 0x0a, 0x53, 0x53, 0x5a, 0x59, 0x00, 0x02}},
  {0x2d6b5a10, 0x7f0e, 0x4c5a, {0x91, 0x0a, 0x53, 0x53, 0x5a, 0x59, 0x00, 0x03}}, {0x2d6b5a10, 0x7f0e, 0x4c5a, {0x91, 0x0a, 0x53, 0x53, 0x5a, 0x59, 0x00, 0x04}}};

// ---------------- 與背景程式通訊 ----------------
struct Rsp { WORD flags; UINT seq; int caret; UINT nc, np; WCHAR commit[SS_MAXTEXT + 1], pre[SS_MAXTEXT + 1]; BYTE attr[SS_MAXTEXT + 1]; };
class Pipe {
  HANDLE h_ = INVALID_HANDLE_VALUE, ev_ = nullptr; ULONGLONG retry_ = 0, launched_ = 0, boot_ = 0; UINT strikes_ = 0, fails_ = 0, gen_ = 0; bool late_ = false; BYTE buf_[SS_BUFSIZE];
 public:
  ~Pipe() { close(); if (ev_) CloseHandle(ev_); }
  void close() { if (h_ != INVALID_HANDLE_VALUE) { CloseHandle(h_); h_ = INVALID_HANDLE_VALUE; } }
  bool ok() const { return h_ != INVALID_HANDLE_VALUE; }
  UINT gen() const { return gen_; }            // 第幾次連線：不同次連線，背景程式那邊是全新的狀態
  bool connect(bool launch) {
    if (ok()) return true;
    ULONGLONG now = GetTickCount64(); if (now < retry_) return false;
    if (!ev_) ev_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD ss = 0; ProcessIdToSessionId(GetCurrentProcessId(), &ss); WCHAR n[96]; wsprintfW(n, SS_PIPE_FMT, ss);
    for (int i = 0; i < 2; i++) {
      h_ = CreateFileW(n, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
      if (h_ != INVALID_HANDLE_VALUE) { DWORD m = PIPE_READMODE_MESSAGE; if (SetNamedPipeHandleState(h_, &m, nullptr, nullptr)) { gen_++; fails_ = 0; return true; } close(); }
      if (GetLastError() == ERROR_PIPE_BUSY) { WaitNamedPipeW(n, 100); continue; }
      break;
    }
    if (launch && now - launched_ > (15000u << fails_)) { launched_ = now; if (start()) boot_ = now; }
    retry_ = now + 400; return false;
  }
  // 使用者正在打字：背景程式剛被叫起來的話等它就緒，別讓按鍵變成英文字母漏出去
  bool ready() {
    if (connect(true)) return true;
    while (boot_ && GetTickCount64() - boot_ < 3000) { Sleep(20); retry_ = 0; if (connect(false)) { boot_ = 0; return true; } }
    if (boot_ && fails_ < 5) fails_++;           // 叫不起來（例如檔案損壞）：之後隔更久才再試
    boot_ = 0; return false;
  }
  bool late() const { return late_; }          // 上一次呼叫是等太久而放棄
  static bool start() {      // 背景程式沒在執行：由一般權限的程式負責啟動（沙箱或系統管理員程式不啟動）
    DWORD pz = 0, ps = sizeof pz; if (!RegGetValueW(HKEY_CURRENT_USER, L"Software\\ShunShou", L"Paused", RRF_RT_REG_DWORD, nullptr, &pz, &ps) && pz) return false;   // 使用者結束了，或正在更新
    HANDLE t; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return false;
    DWORD v = 0, n = 0; bool no = false;
    if (GetTokenInformation(t, TOKEN_INFORMATION_CLASS(29), &v, sizeof v, &n) && v) no = true;            // TokenIsAppContainer
    v = 0; if (GetTokenInformation(t, TokenElevation, &v, sizeof v, &n) && v) no = true;
    CloseHandle(t); if (no) return false;
    WCHAR p[MAX_PATH + 32]; DWORD k = GetModuleFileNameW(gInst, p, MAX_PATH); if (!k || k >= MAX_PATH) return false;
    int cut = 0; while (k > 0 && cut < 2) if (p[--k] == L'\\') cut++;                                      // …\x64\ShunShouTip.dll → …
    if (cut < 2) return false; lstrcpynW(p + k, L"\\ShunShou.exe", 32); if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
    WCHAR c[MAX_PATH + 64]; wsprintfW(c, L"\"%s\" /background", p); STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi;
    if (CreateProcessW(p, c, nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi) || CreateProcessW(p, c, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true; }
    return false;
  }
  bool call(WORD cmd, UINT a, UINT b, UINT c, const RECT* rc, const WCHAR* text, UINT len, Rsp* out) {
    late_ = false; if (!ok()) return false;
    SsReq r; ZeroMemory(&r, sizeof r); r.magic = SS_MAGIC; r.ver = SS_VER; r.cmd = cmd; r.a = a; r.b = b; r.c = c; if (rc) { r.rc[0] = rc->left; r.rc[1] = rc->top; r.rc[2] = rc->right; r.rc[3] = rc->bottom; }
    if (len > 512) { text += len - 512; len = 512; } r.textLen = len;
    BYTE q[sizeof(SsReq) + 1024 + 16]; CopyMemory(q, &r, sizeof r); if (len) CopyMemory(q + sizeof r, text, len * 2);
    OVERLAPPED o; ZeroMemory(&o, sizeof o); o.hEvent = ev_; ResetEvent(ev_); DWORD n = 0;
    if (!TransactNamedPipe(h_, q, DWORD(sizeof r + len * 2), buf_, sizeof buf_, &n, &o)) {
      if (GetLastError() != ERROR_IO_PENDING) { close(); return false; }
      // 電腦忙、硬碟慢時多等一下（按鍵會排隊，不會漏）；真的沒回應才放棄，而且之後不再等這麼久，別一直卡住應用程式
      if (WaitForSingleObject(ev_, strikes_ ? 500 : 3000) != WAIT_OBJECT_0) { CancelIo(h_); GetOverlappedResult(h_, &o, &n, TRUE); close(); late_ = true; if (strikes_ < 6) strikes_++; retry_ = GetTickCount64() + 1500 * strikes_; return false; }
      if (!GetOverlappedResult(h_, &o, &n, FALSE)) { close(); return false; }
    }
    if (n < sizeof(SsResp)) { close(); return false; }
    strikes_ = 0;
    const SsResp* p = (const SsResp*)buf_;
    if (p->magic != SS_MAGIC || p->commitLen > SS_MAXTEXT || p->preLen > SS_MAXTEXT || n < sizeof(SsResp) + p->commitLen * 2 + p->preLen * 3) { close(); return false; }
    if (out) { out->flags = p->flags; out->seq = p->seq; out->caret = p->caret; out->nc = p->commitLen; out->np = p->preLen; const BYTE* d = buf_ + sizeof(SsResp); CopyMemory(out->commit, d, out->nc * 2); out->commit[out->nc] = 0; d += out->nc * 2; CopyMemory(out->pre, d, out->np * 2); out->pre[out->np] = 0; d += out->np * 2; CopyMemory(out->attr, d, out->np); if (out->caret < 0) out->caret = 0; if (out->caret > int(out->np)) out->caret = int(out->np); }
    return true;
  }
};

// ---------------- 顯示屬性（底線樣式） ----------------
class DispAttr : public ITfDisplayAttributeInfo {
  LONG r_ = 1; int i_;
 public:
  explicit DispAttr(int i) : i_(i) { InterlockedIncrement(&gRef); } virtual ~DispAttr() { InterlockedDecrement(&gRef); }
  STDMETHODIMP QueryInterface(REFIID id, void** p) override { if (!p) return E_POINTER; if (id == IID_IUnknown || id == IID_ITfDisplayAttributeInfo) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&r_)); } STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&r_); if (!n) delete this; return ULONG(n); }
  STDMETHODIMP GetGUID(GUID* g) override { *g = ATTR_GUID[i_]; return S_OK; }
  STDMETHODIMP GetDescription(BSTR* b) override { *b = SysAllocString(SS_NAME); return *b ? S_OK : E_OUTOFMEMORY; }
  STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* a) override {
    ZeroMemory(a, sizeof *a); a->crText.type = a->crBk.type = a->crLine.type = TF_CT_NONE;
    switch (i_) { case 0: a->lsStyle = TF_LS_DOT; a->bAttr = TF_ATTR_CONVERTED; break; case 1: a->lsStyle = TF_LS_DASH; a->bAttr = TF_ATTR_INPUT; break;
      case 2: a->lsStyle = TF_LS_SOLID; a->fBoldLine = TRUE; a->crLine.type = TF_CT_COLORREF; a->crLine.cr = RGB(124, 92, 214); a->bAttr = TF_ATTR_CONVERTED; break;
      default: a->lsStyle = TF_LS_SOLID; a->fBoldLine = TRUE; a->crBk.type = TF_CT_COLORREF; a->crBk.cr = RGB(210, 224, 252); a->crText.type = TF_CT_COLORREF; a->crText.cr = RGB(20, 20, 24); a->bAttr = TF_ATTR_TARGET_CONVERTED; }
    return S_OK; }
  STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE*) override { return E_NOTIMPL; } STDMETHODIMP Reset() override { return S_OK; }
};
class EnumAttr : public SsEnumDispAttr {
  LONG r_ = 1; ULONG i_ = 0;
 public:
  EnumAttr() { InterlockedIncrement(&gRef); } virtual ~EnumAttr() { InterlockedDecrement(&gRef); }
  STDMETHODIMP QueryInterface(REFIID id, void** p) override { if (!p) return E_POINTER; if (id == IID_IUnknown || id == SS_IID_EnumDispAttr) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&r_)); } STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&r_); if (!n) delete this; return ULONG(n); }
  STDMETHODIMP Clone(IUnknown** e) override { EnumAttr* n = new (std::nothrow) EnumAttr; if (!n) return E_OUTOFMEMORY; n->i_ = i_; *e = n; return S_OK; }
  STDMETHODIMP Next(ULONG c, ITfDisplayAttributeInfo** p, ULONG* got) override { ULONG k = 0; while (k < c && i_ < 4) { p[k] = new (std::nothrow) DispAttr(int(i_)); if (!p[k]) break; k++; i_++; } if (got) *got = k; return k == c ? S_OK : S_FALSE; }
  STDMETHODIMP Reset() override { i_ = 0; return S_OK; } STDMETHODIMP Skip(ULONG n) override { i_ = i_ + n > 4 ? 4 : i_ + n; return i_ >= 4 ? S_FALSE : S_OK; }
};

// ---------------- 輸入法主體 ----------------
// Ctrl+Alt+逗號：全頁符號表 {5C0E2F7A-3B64-4E0C-9D41-7A6B1F2C8E93}
static const GUID GUID_SYMBOL_KEY = {0x5c0e2f7a, 0x3b64, 0x4e0c, {0x9d, 0x41, 0x7a, 0x6b, 0x1f, 0x2c, 0x8e, 0x93}};
static const TF_PRESERVEDKEY SYMBOL_KEY = {VK_OEM_COMMA, TF_MOD_CONTROL | TF_MOD_ALT};
class Tip;
static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
class Tip : public SsTextInputProcessorEx, public ITfThreadMgrEventSink, public ITfThreadFocusSink, public ITfKeyEventSink, public ITfCompositionSink, public SsDispAttrProvider, public ITfCompartmentEventSink, public SsTextLayoutSink, public SsLangBarItemButton, public ITfSource, public SsFnConfigure {
  LONG r_ = 1; ITfThreadMgr* tm_ = nullptr; TfClientId id_ = 0; DWORD ckTm_ = TF_INVALID_COOKIE, ckFocus_ = TF_INVALID_COOKIE, ckComp_ = TF_INVALID_COOKIE, ckLay_ = TF_INVALID_COOKIE; ITfContext* layCtx_ = nullptr;
  ITfComposition* comp_ = nullptr; ITfContext* ctx_ = nullptr; TfGuidAtom atom_[4] = {0, 0, 0, 0}; HWND wnd_ = nullptr; Pipe pipe_; Rsp* rsp_ = nullptr;
  bool chinese_ = true, composing_ = false, panel_ = false, dirty_ = true, shift_ = false, secure_ = false, password_ = false, keysOn_ = false, inFinish_ = false; ULONGLONG shiftAt_ = 0; ITfLangBarItemSink* lbSink_ = nullptr; bool lbAdded_ = false; RECT lastRc_; bool lastOk_ = false; int miss_ = 0; UINT gen_ = 0;
 public:
  Tip() { InterlockedIncrement(&gRef); SetRectEmpty(&lastRc_); }
  virtual ~Tip() { delete rsp_; InterlockedDecrement(&gRef); }

  STDMETHODIMP QueryInterface(REFIID i, void** p) override {
    if (!p) return E_POINTER; *p = nullptr;
    if (i == IID_IUnknown || i == IID_ITfTextInputProcessor || i == SS_IID_TextInputProcessorEx) *p = static_cast<SsTextInputProcessorEx*>(this);
    else if (i == IID_ITfThreadMgrEventSink) *p = static_cast<ITfThreadMgrEventSink*>(this); else if (i == SS_IID_ThreadFocusSink) *p = static_cast<ITfThreadFocusSink*>(this); else if (i == IID_ITfKeyEventSink) *p = static_cast<ITfKeyEventSink*>(this);
    else if (i == IID_ITfCompositionSink) *p = static_cast<ITfCompositionSink*>(this); else if (i == SS_IID_DispAttrProvider) *p = static_cast<SsDispAttrProvider*>(this); else if (i == IID_ITfCompartmentEventSink) *p = static_cast<ITfCompartmentEventSink*>(this);
    else if (i == SS_IID_TextLayoutSink) *p = static_cast<SsTextLayoutSink*>(this); else if (i == SS_IID_LangBarItem || i == SS_IID_LangBarItemButton) *p = static_cast<SsLangBarItemButton*>(this); else if (i == IID_ITfSource) *p = static_cast<ITfSource*>(this);
    else if (i == SS_IID_FnConfigure || i == SS_IID_Function) *p = static_cast<SsFnConfigure*>(this);
    if (!*p) return E_NOINTERFACE;
    AddRef(); return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&r_)); }
  STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&r_); if (!n) delete this; return ULONG(n); }

  // ---- 啟用 / 停用 ----
  STDMETHODIMP Activate(ITfThreadMgr* t, TfClientId id) override { return ActivateEx(t, id, 0); }
  STDMETHODIMP ActivateEx(ITfThreadMgr* t, TfClientId id, DWORD fl) override {
    tm_ = t; tm_->AddRef(); id_ = id; secure_ = (fl & TF_TMAE_SECUREMODE) != 0; if (!rsp_) rsp_ = new (std::nothrow) Rsp; if (!rsp_) return E_OUTOFMEMORY;
    ITfSource* s; if (SUCCEEDED(tm_->QueryInterface(IID_ITfSource, (void**)&s))) { s->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &ckTm_); s->AdviseSink(SS_IID_ThreadFocusSink, static_cast<ITfThreadFocusSink*>(this), &ckFocus_); s->Release(); }
    ITfKeystrokeMgr* k; if (SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, (void**)&k))) { keysOn_ = SUCCEEDED(k->AdviseKeyEventSink(id_, static_cast<ITfKeyEventSink*>(this), TRUE)); k->PreserveKey(id_, GUID_SYMBOL_KEY, &SYMBOL_KEY, L"全頁符號表", 5); k->Release(); }
    ITfCategoryMgr* c = nullptr; if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&c)) && c) { for (int i = 0; i < 4; i++) c->RegisterGUID(ATTR_GUID[i], &atom_[i]); c->Release(); }
    WNDCLASSW w; ZeroMemory(&w, sizeof w); w.lpfnWndProc = wndProc; w.hInstance = gInst; w.lpszClassName = L"ShunShouTipWnd"; RegisterClassW(&w);
    wnd_ = CreateWindowExW(0, L"ShunShouTipWnd", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, gInst, nullptr); if (wnd_) SetWindowLongPtrW(wnd_, GWLP_USERDATA, LONG_PTR(this));
    if (ITfCompartment* q = openComp()) { ITfSource* z; if (SUCCEEDED(q->QueryInterface(IID_ITfSource, (void**)&z))) { z->AdviseSink(IID_ITfCompartmentEventSink, static_cast<ITfCompartmentEventSink*>(this), &ckComp_); z->Release(); } q->Release(); }
    setOpen(chinese_);
    ITfLangBarItemMgr* lm; if (SUCCEEDED(tm_->QueryInterface(SS_IID_LangBarItemMgr, (void**)&lm)) && lm) { lbAdded_ = SUCCEEDED(lm->AddItem(static_cast<SsLangBarItemButton*>(this))); lm->Release(); }
    if (!secure_) pipe_.connect(true);
    return S_OK;
  }
  STDMETHODIMP Deactivate() override {
    if (!tm_) return S_OK;
    AddRef(); finish();
    if (wnd_) { KillTimer(wnd_, 1); SetWindowLongPtrW(wnd_, GWLP_USERDATA, 0); DestroyWindow(wnd_); wnd_ = nullptr; }
    if (pipe_.ok()) pipe_.call(SC_FOCUS, 0, 0, 0, nullptr, nullptr, 0, nullptr);
    unlayout();
    ITfLangBarItemMgr* lm; if (lbAdded_ && SUCCEEDED(tm_->QueryInterface(SS_IID_LangBarItemMgr, (void**)&lm)) && lm) { lm->RemoveItem(static_cast<SsLangBarItemButton*>(this)); lm->Release(); lbAdded_ = false; }
    rel(lbSink_);
    if (ITfCompartment* q = openComp()) { ITfSource* z; if (ckComp_ != TF_INVALID_COOKIE && SUCCEEDED(q->QueryInterface(IID_ITfSource, (void**)&z))) { z->UnadviseSink(ckComp_); z->Release(); } ckComp_ = TF_INVALID_COOKIE; q->Release(); }
    ITfKeystrokeMgr* k; if (keysOn_ && SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, (void**)&k))) { k->UnpreserveKey(GUID_SYMBOL_KEY, &SYMBOL_KEY); k->UnadviseKeyEventSink(id_); k->Release(); keysOn_ = false; }
    ITfSource* s; if (SUCCEEDED(tm_->QueryInterface(IID_ITfSource, (void**)&s))) { if (ckTm_ != TF_INVALID_COOKIE) s->UnadviseSink(ckTm_); if (ckFocus_ != TF_INVALID_COOKIE) s->UnadviseSink(ckFocus_); ckTm_ = ckFocus_ = TF_INVALID_COOKIE; s->Release(); }
    rel(comp_); rel(ctx_); pipe_.close(); rel(tm_); id_ = 0; composing_ = false; Release(); return S_OK;
  }

  // ---- 中英模式 ----
  ITfCompartment* openComp() { ITfCompartmentMgr* m; ITfCompartment* c = nullptr; if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfCompartmentMgr, (void**)&m))) { m->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &c); m->Release(); } return c; }
  void setOpen(bool on) { if (ITfCompartment* c = openComp()) { VARIANT v, o; VariantInit(&v); VariantInit(&o); if (!(SUCCEEDED(c->GetValue(&o)) && o.vt == VT_I4 && (o.lVal != 0) == on)) { v.vt = VT_I4; v.lVal = on ? 1 : 0; c->SetValue(id_, &v); } c->Release(); } }
  STDMETHODIMP OnChange(REFGUID g) override {
    if (g != GUID_COMPARTMENT_KEYBOARD_OPENCLOSE) return S_OK;
    if (ITfCompartment* c = openComp()) { VARIANT v; VariantInit(&v); if (c->GetValue(&v) == S_OK && v.vt == VT_I4 && (v.lVal != 0) != chinese_) toggle(); c->Release(); } return S_OK;
  }
  // 換了一條連線（背景程式重新啟動過、或太久沒回應）：先前組字的文字留在文件裡，別被新的內容蓋掉
  void lost() { if (comp_) endOnly(); composing_ = panel_ = false; dirty_ = true; }
  void sync() { if (gen_ != pipe_.gen()) { gen_ = pipe_.gen(); lost(); } }
  void toggle() {
    if (!pipe_.connect(true)) return;
    sync(); if (!pipe_.call(SC_TOGGLE, 0, 0, 0, nullptr, nullptr, 0, rsp_)) return;
    chinese_ = (rsp_->flags & RF_CHINESE) != 0; ITfContext* c = focusCtx(); if (c) { apply(c); if (!comp_) caretOnly(c); c->Release(); } setOpen(chinese_); if (lbSink_) lbSink_->OnUpdate(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP);
  }
  ITfContext* focusCtx() { ITfDocumentMgr* d = nullptr; ITfContext* c = nullptr; if (tm_ && tm_->GetFocus(&d) == S_OK && d) { d->GetTop(&c); d->Release(); } return c; }

  // ---- 焦點 ----
  STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; } STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) override { return S_OK; } STDMETHODIMP OnPushContext(ITfContext*) override { return S_OK; } STDMETHODIMP OnPopContext(ITfContext*) override { return S_OK; }
  STDMETHODIMP OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr*) override { finish(); panel_ = false; dirty_ = true; password_ = false; lastOk_ = false; miss_ = 0; if (pipe_.ok()) pipe_.call(SC_FOCUS, now ? 1 : 0, 0, 0, nullptr, nullptr, 0, nullptr); return S_OK; }
  STDMETHODIMP OnSetThreadFocus() override { dirty_ = true; password_ = false; if (!secure_) pipe_.connect(true); return S_OK; }
  STDMETHODIMP OnKillThreadFocus() override { shift_ = false; finish(); panel_ = false; if (wnd_) KillTimer(wnd_, 1); if (pipe_.ok()) pipe_.call(SC_FOCUS, 0, 0, 0, nullptr, nullptr, 0, nullptr); return S_OK; }
  STDMETHODIMP OnSetFocus(BOOL) override { return S_OK; }

  // 結束目前組字：把已轉換的文字留在文件裡
  void finish() {
    if (!comp_ || inFinish_) return;
    inFinish_ = true;
    if (pipe_.ok() && gen_ == pipe_.gen() && pipe_.call(SC_FLUSH, 0, 0, 0, nullptr, nullptr, 0, rsp_)) apply(ctx_); else endOnly();
    inFinish_ = false; composing_ = false;
  }
  void endOnly();

  // ---- 按鍵 ----
  bool blocked(ITfContext* c) {      // 應用程式要求停用鍵盤輸入法的地方
    if (!c || secure_) return true;
    TF_STATUS st; if (c->GetStatus(&st) == S_OK && (st.dwDynamicFlags & TF_SD_READONLY)) return true;
    bool off = false; ITfCompartmentMgr* m; if (SUCCEEDED(c->QueryInterface(IID_ITfCompartmentMgr, (void**)&m))) { const GUID* g[2] = {&GUID_COMPARTMENT_KEYBOARD_DISABLED, &GUID_COMPARTMENT_EMPTYCONTEXT}; for (auto* x : g) { ITfCompartment* q; if (SUCCEEDED(m->GetCompartment(*x, &q)) && q) { VARIANT v; VariantInit(&v); if (q->GetValue(&v) == S_OK && v.vt == VT_I4 && v.lVal) off = true; q->Release(); } } m->Release(); }
    return off;
  }
  static bool keyOf(WPARAM w, UINT* ch, UINT* fl) {
    bool sh = GetKeyState(VK_SHIFT) < 0, ct = GetKeyState(VK_CONTROL) < 0, al = GetKeyState(VK_MENU) < 0, ca = (GetKeyState(VK_CAPITAL) & 1) != 0, np; if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) al = true;
    *ch = SsVkToChar(UINT(w), sh, ca, &np); *fl = (sh ? KF_SHIFT : 0) | (ct ? KF_CTRL : 0) | (al ? KF_ALT : 0) | (ca ? KF_CAPS : 0) | (np ? KF_NUMPAD : 0); return *ch != 0;
  }
  STDMETHODIMP OnTestKeyDown(ITfContext* c, WPARAM w, LPARAM l, BOOL* e) override {
    *e = FALSE;
    if (w == VK_SHIFT) { if (!(l & 0x40000000)) { shift_ = true; shiftAt_ = GetTickCount64(); } return S_OK; }
    shift_ = false;
    if (w == VK_CONTROL || w == VK_MENU || w == VK_LWIN || w == VK_RWIN || w == VK_CAPITAL || w == VK_PROCESSKEY || w == VK_PACKET) return S_OK;
    const bool sym = w == VK_OEM_COMMA && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) < 0;      // Ctrl+Alt+逗號：全頁符號表，英文模式也能用
    if (!composing_ && !chinese_ && !panel_ && !sym) { dirty_ = true; return S_OK; }      // 英文模式且未組字：完全不打擾
    if (blocked(c) || password_) return S_OK;
    if (!pipe_.ready()) { lost(); return S_OK; }
    sync(); UINT ch, fl; keyOf(w, &ch, &fl);
    if (!pipe_.call(SC_TEST, UINT(w), ch, fl, nullptr, nullptr, 0, rsp_)) {
      const bool late = pipe_.late(); lost(); if (late || !pipe_.ready()) return S_OK;
      sync(); if (!pipe_.call(SC_TEST, UINT(w), ch, fl, nullptr, nullptr, 0, rsp_)) return S_OK;                      // 背景程式剛重新啟動過：接上新的，這個鍵照樣處理
    }
    chinese_ = (rsp_->flags & RF_CHINESE) != 0; panel_ = (rsp_->flags & RF_PANEL) != 0; *e = (rsp_->flags & RF_EATEN) != 0;
    if (*e && !composing_ && !checkContext(c)) *e = FALSE;                                 // 密碼欄
    if (!*e) { dirty_ = true; if (!composing_) pipe_.call(SC_HIDE, 0, 0, 0, nullptr, nullptr, 0, nullptr); }
    return S_OK;
  }
  STDMETHODIMP OnKeyDown(ITfContext* c, WPARAM w, LPARAM l, BOOL* e) override {
    OnTestKeyDown(c, w, l, e); if (!*e) return S_OK;
    UINT ch, fl; keyOf(w, &ch, &fl);
    if (!pipe_.call(SC_KEY, UINT(w), ch, fl, nullptr, nullptr, 0, rsp_)) { *e = FALSE; if (comp_) endOnly(); composing_ = false; return S_OK; }
    *e = (rsp_->flags & RF_EATEN) != 0; apply(c); return S_OK;
  }
  STDMETHODIMP OnTestKeyUp(ITfContext* c, WPARAM w, LPARAM, BOOL* e) override { *e = FALSE; if (w == VK_SHIFT && shift_) { shift_ = false; if (GetTickCount64() - shiftAt_ < 600 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0 && GetKeyState(VK_LBUTTON) >= 0 && !blocked(c)) toggle(); } return S_OK; }
  STDMETHODIMP OnKeyUp(ITfContext* c, WPARAM w, LPARAM l, BOOL* e) override { return OnTestKeyUp(c, w, l, e); }
  STDMETHODIMP OnPreservedKey(ITfContext* c, REFGUID g, BOOL* e) override { *e = FALSE; return g == GUID_SYMBOL_KEY && c ? OnKeyDown(c, VK_OEM_COMMA, 1, e) : S_OK; }

  // ---- 組字 ----
  bool checkContext(ITfContext* c);              // 讀游標前文字、檢查是否密碼欄；false＝不可輸入
  void apply(ITfContext* c);
  void caretOnly(ITfContext* c);
  HRESULT write(TfEditCookie ec, ITfContext* c, const WCHAR* commit, UINT nc, const WCHAR* pre, UINT np, const BYTE* at, int caret);
  void sendCaret(TfEditCookie ec, ITfContext* c, bool force);
  HRESULT readCtx(TfEditCookie ec, ITfContext* c);
  void endNow(TfEditCookie ec) { if (comp_) { ITfComposition* q = comp_; comp_ = nullptr; q->EndComposition(ec); q->Release(); } rel(ctx_); unlayout(); }
  STDMETHODIMP OnCompositionTerminated(TfEditCookie, ITfComposition* q) override {      // 應用程式自行結束組字
    if (comp_ && q == comp_) { rel(comp_); rel(ctx_); unlayout(); composing_ = false; dirty_ = true; if (wnd_) KillTimer(wnd_, 1); if (pipe_.ok()) pipe_.call(SC_TERMINATED, 0, 0, 0, nullptr, nullptr, 0, nullptr); } return S_OK;
  }
  void layoutOn(ITfContext* c) { if (layCtx_ == c) return; unlayout(); ITfSource* s; if (SUCCEEDED(c->QueryInterface(IID_ITfSource, (void**)&s))) { if (SUCCEEDED(s->AdviseSink(SS_IID_TextLayoutSink, static_cast<SsTextLayoutSink*>(this), &ckLay_))) { layCtx_ = c; c->AddRef(); } s->Release(); } }
  void unlayout() { if (!layCtx_) return; ITfSource* s; if (SUCCEEDED(layCtx_->QueryInterface(IID_ITfSource, (void**)&s))) { s->UnadviseSink(ckLay_); s->Release(); } rel(layCtx_); ckLay_ = TF_INVALID_COOKIE; }
  STDMETHODIMP OnLayoutChange(ITfContext* c, int code, ITfContextView*) override { if (code == 1 && comp_ && c == ctx_ && wnd_) SetTimer(wnd_, 2, 15, nullptr); return S_OK; }
  void tick(UINT id) {
    if (id == 2) { KillTimer(wnd_, 2); ITfContext* c = comp_ && ctx_ ? ctx_ : nullptr; if (c) c->AddRef(); else c = focusCtx(); if (c) { caretOnly(c); c->Release(); } return; }
    if (!pipe_.ok() || gen_ != pipe_.gen()) { KillTimer(wnd_, 1); return; }
    if (!pipe_.call(SC_POLL, 0, 0, 0, nullptr, nullptr, 0, rsp_)) { KillTimer(wnd_, 1); return; }
    if (rsp_->flags & RF_CHANGED) { ITfContext* c = comp_ && ctx_ ? ctx_ : nullptr; if (c) c->AddRef(); else c = focusCtx(); if (c) { apply(c); c->Release(); } } else if (!(rsp_->flags & RF_POLL)) KillTimer(wnd_, 1);
  }

  // ---- 顯示屬性 ----
  STDMETHODIMP EnumDisplayAttributeInfo(IUnknown** e) override { *e = new (std::nothrow) EnumAttr; return *e ? S_OK : E_OUTOFMEMORY; }
  STDMETHODIMP GetDisplayAttributeInfo(REFGUID g, ITfDisplayAttributeInfo** p) override { *p = nullptr; for (int i = 0; i < 4; i++) if (g == ATTR_GUID[i]) { *p = new (std::nothrow) DispAttr(i); return *p ? S_OK : E_OUTOFMEMORY; } return E_INVALIDARG; }

  // ---- 工作列的 中／英 圖示 ----
  STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* i) override { ZeroMemory(i, sizeof *i); i->clsidService = CLSID_ShunShou; i->guidItem = SS_GUID_LBI_INPUTMODE; i->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY; lstrcpynW(i->szDescription, SS_NAME, 32); return S_OK; }
  STDMETHODIMP GetStatus(DWORD* s) override { *s = 0; return S_OK; } STDMETHODIMP Show(BOOL) override { return E_NOTIMPL; }
  STDMETHODIMP GetTooltipString(BSTR* b) override { *b = SysAllocString(chinese_ ? L"順手注音：中文（按 Shift 切換）" : L"順手注音：英文（按 Shift 切換）"); return *b ? S_OK : E_OUTOFMEMORY; }
  STDMETHODIMP OnClick(int k, POINT, const RECT*) override { if (k == SS_CLK_LEFT) toggle(); else openSettings(); return S_OK; }
  STDMETHODIMP InitMenu(IUnknown*) override { return S_OK; } STDMETHODIMP OnMenuSelect(UINT) override { return S_OK; }
  STDMETHODIMP GetIcon(HICON* h) override { DWORD light = 0, n = sizeof light; RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n); int id = (chinese_ ? 111 : 112) + (light ? 2 : 0); *h = HICON(LoadImageW(gInst, MAKEINTRESOURCEW(id), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0)); return *h ? S_OK : E_FAIL; }
  STDMETHODIMP GetText(BSTR* b) override { *b = SysAllocString(chinese_ ? L"中" : L"英"); return *b ? S_OK : E_OUTOFMEMORY; }
  STDMETHODIMP AdviseSink(REFIID i, IUnknown* p, DWORD* ck) override { if (i != SS_IID_LangBarItemSink || !p) return CONNECT_E_CANNOTCONNECT; if (lbSink_) return CONNECT_E_ADVISELIMIT; if (FAILED(p->QueryInterface(SS_IID_LangBarItemSink, (void**)&lbSink_))) { lbSink_ = nullptr; return E_NOINTERFACE; } *ck = 0x5353; return S_OK; }
  STDMETHODIMP UnadviseSink(DWORD ck) override { if (ck != 0x5353 || !lbSink_) return CONNECT_E_NOCONNECTION; rel(lbSink_); return S_OK; }
  static void openSettings() { WCHAR p[MAX_PATH + 32]; DWORD k = GetModuleFileNameW(gInst, p, MAX_PATH); int cut = 0; while (k > 0 && cut < 2) if (p[--k] == L'\\') cut++; if (cut < 2) return; lstrcpynW(p + k, L"\\ShunShou.exe", 32); WCHAR c[MAX_PATH + 64]; wsprintfW(c, L"\"%s\" /settings", p); STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi; if (CreateProcessW(p, c, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); } }
  // ---- Windows 設定頁的「選項」 ----
  STDMETHODIMP GetDisplayName(BSTR* b) override { *b = SysAllocString(SS_NAME); return *b ? S_OK : E_OUTOFMEMORY; }
  STDMETHODIMP Show(HWND, LANGID, REFGUID) override { openSettings(); return S_OK; }
};
static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_TIMER) { Tip* t = (Tip*)GetWindowLongPtrW(h, GWLP_USERDATA); if (t) { t->AddRef(); t->tick(UINT(w)); t->Release(); } else KillTimer(h, w); return 0; } return DefWindowProcW(h, m, w, l); }

// ---------------- 編輯工作階段 ----------------
class Edit : public ITfEditSession {
  LONG r_ = 1;
 public:
  enum K { WRITE, CARET, READ, END } k; Tip* t; ITfContext* c; WCHAR *commit = nullptr, *pre = nullptr; BYTE* at = nullptr; UINT nc = 0, np = 0; int caret = 0;
  Edit(K kk, Tip* tt, ITfContext* cc) : k(kk), t(tt), c(cc) { t->AddRef(); c->AddRef(); InterlockedIncrement(&gRef); }
  virtual ~Edit() { t->Release(); c->Release(); HeapFree(GetProcessHeap(), 0, commit); HeapFree(GetProcessHeap(), 0, pre); HeapFree(GetProcessHeap(), 0, at); InterlockedDecrement(&gRef); }
  bool load(const Rsp* r) { HANDLE h = GetProcessHeap(); nc = r->nc; np = r->np; caret = r->caret; commit = (WCHAR*)HeapAlloc(h, 0, nc * 2 + 2); pre = (WCHAR*)HeapAlloc(h, 0, np * 2 + 2); at = (BYTE*)HeapAlloc(h, 0, np + 1); if (!commit || !pre || !at) return false; CopyMemory(commit, r->commit, nc * 2 + 2); CopyMemory(pre, r->pre, np * 2 + 2); CopyMemory(at, r->attr, np); return true; }
  STDMETHODIMP QueryInterface(REFIID i, void** p) override { if (!p) return E_POINTER; if (i == IID_IUnknown || i == IID_ITfEditSession) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&r_)); } STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&r_); if (!n) delete this; return ULONG(n); }
  STDMETHODIMP DoEditSession(TfEditCookie ec) override { switch (k) { case WRITE: return t->write(ec, c, commit, nc, pre, np, at, caret); case CARET: t->sendCaret(ec, c, false); return S_OK; case READ: return t->readCtx(ec, c); case END: t->endNow(ec); return S_OK; } return E_FAIL; }
};
static HRESULT session(ITfContext* c, TfClientId id, Edit* e, bool write) {
  HRESULT hr = E_FAIL, rq = c->RequestEditSession(id, e, TF_ES_SYNC | (write ? TF_ES_READWRITE : TF_ES_READ), &hr);
  if (FAILED(rq) || hr == TS_E_SYNCHRONOUS) rq = c->RequestEditSession(id, e, TF_ES_ASYNCDONTCARE | (write ? TF_ES_READWRITE : TF_ES_READ), &hr);
  return FAILED(rq) ? rq : hr;
}
void Tip::apply(ITfContext* c) {
  chinese_ = (rsp_->flags & RF_CHINESE) != 0; composing_ = (rsp_->flags & RF_COMPOSING) != 0; panel_ = (rsp_->flags & RF_PANEL) != 0; bool poll = (rsp_->flags & RF_POLL) != 0;
  if (c && (rsp_->nc || rsp_->np || comp_)) { Edit* e = new (std::nothrow) Edit(Edit::WRITE, this, comp_ && ctx_ ? ctx_ : c); if (e) { if (e->load(rsp_)) session(e->c, id_, e, true); e->Release(); } }
  else if (c) caretOnly(c);                                        // 只有灰字或模式提示：仍需位置
  if (wnd_) { if (poll) SetTimer(wnd_, 1, 45, nullptr); else KillTimer(wnd_, 1); }
}
void Tip::caretOnly(ITfContext* c) { Edit* e = new (std::nothrow) Edit(Edit::CARET, this, c); if (e) { session(c, id_, e, false); e->Release(); } }
void Tip::endOnly() { if (!comp_ || !ctx_) return; Edit* e = new (std::nothrow) Edit(Edit::END, this, ctx_); if (e) { session(ctx_, id_, e, true); e->Release(); } }
bool Tip::checkContext(ITfContext* c) { password_ = false; Edit* e = new (std::nothrow) Edit(Edit::READ, this, c); if (e) { session(c, id_, e, false); e->Release(); } return !password_; }

HRESULT Tip::readCtx(TfEditCookie ec, ITfContext* c) {
  TF_SELECTION s; ULONG n = 0; ZeroMemory(&s, sizeof s); bool priv = false;
  if (FAILED(c->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &s, &n)) || !n || !s.range) return S_OK;
  ITfReadOnlyProperty* p = nullptr;                                 // 輸入範圍：密碼類一律不介入
  if (SUCCEEDED(c->GetAppProperty(SS_PROP_INPUTSCOPE, &p)) && p) {
    VARIANT v; VariantInit(&v);
    if (SUCCEEDED(p->GetValue(ec, s.range, &v)) && v.vt == VT_UNKNOWN && v.punkVal) { ITfInputScope* q; if (SUCCEEDED(v.punkVal->QueryInterface(SS_IID_InputScope, (void**)&q))) { InputScope* a = nullptr; UINT k = 0; if (SUCCEEDED(q->GetInputScopes(&a, &k)) && a) { for (UINT i = 0; i < k; i++) { int x = int(a[i]); if (x == 31 || (x >= 63 && x <= 66)) password_ = true; if (x == 61) priv = true; } CoTaskMemFree(a); } q->Release(); } }
    VariantClear(&v); p->Release();
  }
  if (!password_ && dirty_) {
    WCHAR b[130]; ULONG got = 0; bool ok = false; ITfRange* r = nullptr;
    if (SUCCEEDED(s.range->Clone(&r)) && r) { LONG m = 0; r->Collapse(ec, TF_ANCHOR_START); if (SUCCEEDED(r->ShiftStart(ec, -120, &m, nullptr)) && SUCCEEDED(r->GetText(ec, 0, b, 128, &got))) ok = true; r->Release(); }
    pipe_.call(SC_BEFORE, priv ? 1 : 0, 0, 0, nullptr, b, ok ? UINT(got) : 0, nullptr); dirty_ = false;
  }
  s.range->Release(); return S_OK;
}

HRESULT Tip::write(TfEditCookie ec, ITfContext* c, const WCHAR* commit, UINT nc, const WCHAR* pre, UINT np, const BYTE* at, int caret) {
  if (nc) {                                                          // 1) 送出
    ITfRange* r = nullptr;
    if (comp_ && SUCCEEDED(comp_->GetRange(&r)) && r) { ITfProperty* p; if (SUCCEEDED(c->GetProperty(GUID_PROP_ATTRIBUTE, &p))) { p->Clear(ec, r); p->Release(); } r->SetText(ec, 0, commit, LONG(nc)); }
    else { ITfInsertAtSelection* ins; if (SUCCEEDED(c->QueryInterface(IID_ITfInsertAtSelection, (void**)&ins))) { ins->InsertTextAtSelection(ec, 0, commit, LONG(nc), &r); ins->Release(); } }
    if (r) { r->Collapse(ec, TF_ANCHOR_END); TF_SELECTION s; s.range = r; s.style.ase = TF_AE_NONE; s.style.fInterimChar = FALSE; c->SetSelection(ec, 1, &s); r->Release(); }
    endNow(ec);
  }
  if (!np) {                                                         // 2) 組字清空
    if (comp_) { ITfRange* r; if (SUCCEEDED(comp_->GetRange(&r)) && r) { r->SetText(ec, 0, L"", 0); r->Release(); } endNow(ec); }
    sendCaret(ec, c, true); return S_OK;
  }
  if (!comp_) {                                                      // 3) 開始組字
    ITfInsertAtSelection* ins = nullptr; ITfContextComposition* cc = nullptr; ITfRange* r = nullptr;
    if (SUCCEEDED(c->QueryInterface(IID_ITfInsertAtSelection, (void**)&ins)) && SUCCEEDED(c->QueryInterface(IID_ITfContextComposition, (void**)&cc)) && SUCCEEDED(ins->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &r)) && r) { if (FAILED(cc->StartComposition(ec, r, static_cast<ITfCompositionSink*>(this), &comp_))) comp_ = nullptr; }
    if (r) r->Release();
    if (ins) ins->Release();
    if (cc) cc->Release();
    if (!comp_) { composing_ = false; pipe_.call(SC_TERMINATED, 0, 0, 0, nullptr, nullptr, 0, nullptr); return E_FAIL; }      // 應用程式拒絕組字
    rel(ctx_); ctx_ = c; c->AddRef(); layoutOn(c);
  }
  ITfRange* r = nullptr; if (FAILED(comp_->GetRange(&r)) || !r) return E_FAIL;
  r->SetText(ec, 0, pre, LONG(np));
  ITfProperty* p = nullptr;                                          // 4) 底線樣式
  if (SUCCEEDED(c->GetProperty(GUID_PROP_ATTRIBUTE, &p)) && p) {
    for (UINT i = 0; i < np;) { UINT j = i; while (j < np && at[j] == at[i]) j++; ITfRange* q; if (atom_[at[i] & 3] && SUCCEEDED(r->Clone(&q)) && q) { LONG m; q->Collapse(ec, TF_ANCHOR_START); q->ShiftEnd(ec, LONG(j), &m, nullptr); q->ShiftStart(ec, LONG(i), &m, nullptr); VARIANT v; v.vt = VT_I4; v.lVal = LONG(atom_[at[i] & 3]); p->SetValue(ec, q, &v); q->Release(); } i = j; }
    p->Release();
  }
  ITfRange* q; if (SUCCEEDED(r->Clone(&q)) && q) { LONG m; q->Collapse(ec, TF_ANCHOR_START); q->ShiftEnd(ec, caret, &m, nullptr); q->Collapse(ec, TF_ANCHOR_END); TF_SELECTION s; s.range = q; s.style.ase = TF_AE_NONE; s.style.fInterimChar = FALSE; c->SetSelection(ec, 1, &s); q->Release(); }
  r->Release(); sendCaret(ec, c, true); return S_OK;
}

void Tip::sendCaret(TfEditCookie ec, ITfContext* c, bool force) {
  if (!pipe_.ok()) return;
  RECT rc; SetRectEmpty(&rc); bool ok = false; ITfContextView* v = nullptr;
  if (SUCCEEDED(c->GetActiveView(&v)) && v) {
    TF_SELECTION s; ULONG n = 0; ZeroMemory(&s, sizeof s);
    if (SUCCEEDED(c->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &s, &n)) && n && s.range) {
      BOOL cl; ITfRange* q = nullptr;
      if (comp_ && SUCCEEDED(s.range->Clone(&q)) && q) {              // 取游標前一個字的右緣，比零寬度的游標可靠
        LONG m = 0; q->Collapse(ec, TF_ANCHOR_START); ITfRange* cr = nullptr; bool inside = false;
        if (SUCCEEDED(comp_->GetRange(&cr)) && cr) { LONG cmp = 0; if (SUCCEEDED(q->CompareStart(ec, cr, TF_ANCHOR_START, &cmp)) && cmp > 0) inside = true; cr->Release(); }
        if (inside && SUCCEEDED(q->ShiftStart(ec, -1, &m, nullptr)) && m == -1) { RECT t; if (v->GetTextExt(ec, q, &t, &cl) == S_OK && t.bottom > t.top && t.right > t.left && t.bottom - t.top < 400) { rc = t; rc.left = rc.right; ok = true; } }
        q->Release();
      }
      if (!ok) { RECT t; if (v->GetTextExt(ec, s.range, &t, &cl) == S_OK && t.bottom > t.top && t.bottom - t.top < 400) { rc = t; ok = true; } }
      s.range->Release();
    }
    HWND w = nullptr;
    if (ok && SUCCEEDED(v->GetWnd(&w)) && w) {                        // 不支援高解析度的舊程式：換算成實際像素
      typedef BOOL(WINAPI * F)(HWND, POINT*); static F f = (F)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "LogicalToPhysicalPointForPerMonitorDPI"); if (f) { POINT a = {rc.left, rc.top}, b = {rc.right, rc.bottom}; if (f(w, &a) && f(w, &b)) { rc.left = a.x; rc.top = a.y; rc.right = b.x; rc.bottom = b.y; } } }
    v->Release();
  }
  if (!ok && wnd_ && miss_ < 5) {                                    // 版面還沒排好（瀏覽器常見）：稍後再問，先沿用原位置
    miss_++; SetTimer(wnd_, 2, 20, nullptr); if (lastOk_ && force) pipe_.call(SC_CARET, 1, 0, 0, &lastRc_, nullptr, 0, nullptr); return; }
  if (ok) miss_ = 0;
  if (!force && ok == lastOk_ && EqualRect(&rc, &lastRc_) && comp_) return;
  lastOk_ = ok; lastRc_ = rc; pipe_.call(SC_CARET, ok ? 1 : 0, 0, 0, &rc, nullptr, 0, nullptr);
}

// ---------------- COM 進出口 ----------------
class Factory : public IClassFactory {
 public:
  STDMETHODIMP QueryInterface(REFIID i, void** p) override { if (!p) return E_POINTER; if (i == IID_IUnknown || i == IID_IClassFactory) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&gRef)); } STDMETHODIMP_(ULONG) Release() override { return ULONG(InterlockedDecrement(&gRef)); }
  STDMETHODIMP CreateInstance(IUnknown* o, REFIID i, void** p) override { if (!p) return E_POINTER; *p = nullptr; if (o) return CLASS_E_NOAGGREGATION; Tip* t = new (std::nothrow) Tip; if (!t) return E_OUTOFMEMORY; HRESULT h = t->QueryInterface(i, p); t->Release(); return h; }
  STDMETHODIMP LockServer(BOOL l) override { if (l) InterlockedIncrement(&gRef); else InterlockedDecrement(&gRef); return S_OK; }
};
static Factory* factory() { alignas(Factory) static BYTE m[sizeof(Factory)]; static LONG on = 0; if (!InterlockedExchange(&on, 1)) new (m) Factory; return (Factory*)m; }
STDAPI DllGetClassObject(REFCLSID c, REFIID i, void** p) { if (!p) return E_POINTER; *p = nullptr; return c == CLSID_ShunShou ? factory()->QueryInterface(i, p) : CLASS_E_CLASSNOTAVAILABLE; }
STDAPI DllCanUnloadNow() { return gRef > 0 ? S_FALSE : S_OK; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID end) { if (r == DLL_PROCESS_ATTACH) { gInst = h; DisableThreadLibraryCalls(h); } else if (r == DLL_PROCESS_DETACH && !end) UnregisterClassW(L"ShunShouTipWnd", gInst); return TRUE; }

static LONG setReg(HKEY root, const WCHAR* path, const WCHAR* name, const WCHAR* val) { HKEY k; LONG e = RegCreateKeyExW(root, path, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr); if (e) return e; e = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)val, DWORD((lstrlenW(val) + 1) * 2)); RegCloseKey(k); return e; }
static const GUID* CATS[] = {&SS_CAT_KEYBOARD, &SS_CAT_DISPLAYATTR, &SS_CAT_COMLESS, &SS_CAT_INPUTMODE, &SS_CAT_IMMERSIVE, &SS_CAT_SYSTRAY};
STDAPI DllUnregisterServer() {
  HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  ITfCategoryMgr* c; if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&c))) { for (auto* g : CATS) c->UnregisterCategory(CLSID_ShunShou, *g, CLSID_ShunShou); c->Release(); }
  ITfInputProcessorProfiles* p; if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, (void**)&p))) { p->RemoveLanguageProfile(CLSID_ShunShou, SS_LANGID, GUID_ShunShouProfile); p->Unregister(CLSID_ShunShou); p->Release(); }
  RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\" SS_CLSID_STR);
  if (SUCCEEDED(co)) CoUninitialize();
  return S_OK;
}
STDAPI DllRegisterServer() {
  WCHAR me[MAX_PATH]; DWORD n = GetModuleFileNameW(gInst, me, MAX_PATH); if (!n || n >= MAX_PATH) return E_FAIL;
  const WCHAR* k = L"SOFTWARE\\Classes\\CLSID\\" SS_CLSID_STR; const WCHAR* ki = L"SOFTWARE\\Classes\\CLSID\\" SS_CLSID_STR L"\\InprocServer32";
  if (setReg(HKEY_LOCAL_MACHINE, k, nullptr, SS_NAME) || setReg(HKEY_LOCAL_MACHINE, ki, nullptr, me) || setReg(HKEY_LOCAL_MACHINE, ki, L"ThreadingModel", L"Apartment")) return SELFREG_E_CLASS;
  HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), hr = E_FAIL;
  ITfInputProcessorProfiles* p;
  if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, (void**)&p))) {
    hr = p->Register(CLSID_ShunShou);
    if (SUCCEEDED(hr)) { ITfInputProcessorProfileMgr* m; HRESULT h2 = p->QueryInterface(IID_ITfInputProcessorProfileMgr, (void**)&m); if (SUCCEEDED(h2)) { hr = m->RegisterProfile(CLSID_ShunShou, SS_LANGID, GUID_ShunShouProfile, SS_NAME, ULONG(lstrlenW(SS_NAME)), me, ULONG(lstrlenW(me)), 0, nullptr, 0, TRUE, 0); m->Release(); } if (FAILED(h2) || FAILED(hr)) hr = p->AddLanguageProfile(CLSID_ShunShou, SS_LANGID, GUID_ShunShouProfile, SS_NAME, ULONG(lstrlenW(SS_NAME)), me, ULONG(lstrlenW(me)), 0); }
    p->Release();
  }
  if (SUCCEEDED(hr)) { ITfCategoryMgr* c; if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&c))) { for (auto* g : CATS) c->RegisterCategory(CLSID_ShunShou, *g, CLSID_ShunShou); c->Release(); } }
  if (SUCCEEDED(co)) CoUninitialize();
  if (FAILED(hr)) DllUnregisterServer();
  return hr;
}
