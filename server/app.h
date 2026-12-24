#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../common/ipc.h"
#include "../engine/ai_text.h"
#include "../engine/composer.h"

#define APP_VERSION L"0.4.2"
#define APP_VERSION_A "0.4.2"

inline std::u16string W2U(const std::wstring& w) { return std::u16string(reinterpret_cast<const char16_t*>(w.data()), w.size()); }
inline std::wstring U2W(const std::u16string& u) { return std::wstring(reinterpret_cast<const wchar_t*>(u.data()), u.size()); }
inline std::wstring A2W(const std::string& s) { return U2W(ss::toUtf16(s)); }
inline std::string W2A(const std::wstring& w) { return ss::toUtf8(W2U(w)); }

enum Engine { ENG_AUTO = 0, ENG_CLAUDE = 1, ENG_GEMINI = 2, ENG_LOCAL = 3, ENG_OFF = 4 };

struct Config {
  ss::Settings s;
  int engine = ENG_OFF;
  std::string claudeKey, geminiKey;                 // 記憶體中為明碼，存檔以 DPAPI 加密
  std::string claudeModel = "claude-haiku-5-5", geminiModel = "gemini-3.5-flash-lite";
  std::string claudeUrl = "https://api.anthropic.com", geminiUrl = "https://generativelanguage.googleapis.com";
  std::string localUrl = "http://127.0.0.1:11434/v1", localModel;
  int delayMs = 280, minGapMs = 700;
  double capUsd = 20, priceIn = 0.10, priceOut = 0.50;   // 每百萬 token
  int geminiDay = 450, geminiMin = 12, claudeMin = 45;
  bool sendBefore = true;
  int fontPx = 18; int ghostStyle = 0;              // 0 行內 1 下方
  int enKey = 0;                                    // 英文修正快捷鍵 0 Ctrl+Alt+E 1 Ctrl+Alt+G 2 Ctrl+Alt+F 3 不使用
  std::string blockApps = "keepass.exe;keepassxc.exe;1password.exe;bitwarden.exe";
};
struct Usage { std::string month, day; double usd = 0; long claudeCalls = 0, geminiCalls = 0, tokIn = 0, tokOut = 0; };

struct Client {
  std::unique_ptr<ss::Session> s;
  RECT caret{}; int caretState = 0; /* 0 未知 1 正確 2 取不到 */ bool focused = false, local = false, priv = false; ULONGLONG uiWait = 0;
  uint32_t seq = 1, sentSeq = 0; std::u16string pend;      // pend：滑鼠點選的符號，等輸入法下次來取
 
  std::wstring exe; bool noAi = false;
  uint64_t aiRev = 0; ULONGLONG aiDue = 0, aiAsk = 0; int aiCells = 0; int inflight = 0; bool aiForce = false;
  ULONGLONG modeTip = 0;
};

struct UiState {
  bool visible = false, caretOk = false, idle = false; RECT caret{}; ss::View v; ULONGLONG modeTip = 0; bool local = false;
};

struct App {
  std::recursive_mutex mx;
  std::unique_ptr<ss::Model> model; std::unique_ptr<ss::UserModel> user;
  Config cfg; Usage use;
  std::vector<std::shared_ptr<Client>> clients; std::weak_ptr<Client> active;
  UiState ui;
  HWND main = nullptr; HINSTANCE inst = nullptr;
  std::wstring dir, dataDir;                        // 程式目錄、使用者資料目錄
  bool portable = false;
  std::deque<std::string> recent;                   // 最近送出的按鍵紀錄（只放記憶體，供使用者自己複製回報）
  std::condition_variable_any aiCv; std::atomic<bool> quit{false};
  // AI 量測
  std::deque<double> lat; std::string lastErr; std::string lastEngine; ULONGLONG lastErrAt = 0;
};
extern App g;

#define WM_APP_UI (WM_APP + 1)
#define WM_APP_TRAY (WM_APP + 2)
#define WM_APP_SPEED (WM_APP + 3)
#define WM_APP_WAIT (WM_APP + 4)

// config.cpp
bool loadConfig(); bool saveConfig(); void loadUser(); void saveUser(bool force); void saveUsage();
std::string dpapi(const std::string& in, bool protect); void loadPhrases(); bool savePhrases(); void showPhrases(HWND parent); bool writeFile(const std::wstring& p, const std::string& d); bool readFile(const std::wstring& p, std::string* d);
// ipc.cpp
void ipcStart(); void ipcStop(); void touchModel();
struct Reply { bool eaten = false; std::u16string commit; };
Reply clientKey(const std::shared_ptr<Client>& c, const ss::KeyInput& k);
void clientToggle(const std::shared_ptr<Client>& c, std::u16string* commit);
void clientFocus(const std::shared_ptr<Client>& c, bool in);
void clientCaret(const std::shared_ptr<Client>& c, const RECT& r, bool ok);
void publish(const std::shared_ptr<Client>& c);
std::shared_ptr<Client> newClient(const std::wstring& exe, bool local); void dropClient(const std::shared_ptr<Client>& c);
bool aiEnabled();
// net.cpp
struct HttpResult { int status = 0; std::string body, err; double ttft = 0, total = 0; long retryAfter = 0; long rpm = 0; };
typedef bool (*ChunkFn)(void* ctx, const char* p, size_t n);
HttpResult httpPost(const std::string& url, const std::vector<std::string>& headers, const std::string& body, ChunkFn fn, void* ctx, int timeoutMs);
HttpResult httpGet(const std::string& url, const std::vector<std::string>& headers, int timeoutMs);
// ai.cpp
void aiStart(); void aiStop(); void aiKick(); void aiReset();
bool aiReady(std::string* why);                   // 有沒有引擎與金鑰可用；呼叫者需持有 g.mx
bool aiEnglish(const std::u16string& text, std::u16string* fixed, std::u16string* zh, std::vector<std::string>* odd, std::string* err);   // odd＝沒有修改、但字典裡沒有的字。會等網路，別在介面執行緒呼叫
std::string aiSpeedTest(const Config& c, std::atomic<bool>* cancel);
std::wstring aiStatus();
double aiMedian();
// ui.cpp
bool uiInit(); void uiUpdate(); void uiShutdown(); int uiScale(HWND h);
struct EnView { std::wstring msg;                                                 // 一行訊息（查詢中、沒有錯、出錯）
  std::u16string fixed, orig, zh; ss::EnDiff diff; bool ask = false, tab = true, enter = true; };      // ask＝預覽：等使用者決定；tab、enter＝這兩個鍵可用
void uiEnglish(const EnView* v, const RECT& at);  // nullptr＝收起來
bool uiEnglishHit(POINT p);                       // 滑鼠是不是在預覽上
// english.cpp：英文修正（快捷鍵 → 預覽 → Tab 採用／Esc 不要）
#define WM_APP_EN (WM_APP + 6)
#define T_ENGLISH 5
bool enRegister(); void enHotkey(int id); void enMessage(WPARAM w, LPARAM l); void enTick(); void enStop(); void enRender(UINT fmt); void enRenderAll();
bool enComposing(const std::shared_ptr<Client>& c, const ss::KeyInput& k);      // 組字中按 Tab／Enter／Esc；回傳是否已處理。以下兩個呼叫者需持有 g.mx
bool enActive(const std::shared_ptr<Client>& c);
extern const wchar_t* EN_KEYS[4];
// settings.cpp / tryout.cpp
void showSettings(HWND parent); void showTryout(bool first); bool tryoutMessage(MSG* m);
HWND tryoutWindow(); std::wstring tryoutLine(RECT* at); void tryoutInsert(const std::wstring& t); void clientPick(const std::shared_ptr<Client>& c, int i, bool keep); bool tryoutReplace(const std::wstring& was, const std::wstring& now);
