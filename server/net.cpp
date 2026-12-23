#include "app.h"
#include <winhttp.h>
#ifndef WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
#define WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL 133
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

static HINTERNET session() {      // 整個程式共用一個工作階段，讓連線可以重複使用（省下 TLS 交握時間）
  static HINTERNET s = [] {
    HINTERNET h = WinHttpOpen(L"ShunShouIME/" APP_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!h) h = WinHttpOpen(L"ShunShouIME/" APP_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    DWORD v = 1; if (h) WinHttpSetOption(h, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &v, sizeof v);
    return h;
  }();
  return s;
}
static double nowSec() { static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }(); LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart) / double(f.QuadPart); }
static std::string werr(const char* where) { DWORD e = GetLastError(); const char* m = e == ERROR_WINHTTP_TIMEOUT ? "逾時" : e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "找不到主機（DNS）" : e == ERROR_WINHTTP_CANNOT_CONNECT ? "無法連線" : e == ERROR_WINHTTP_SECURE_FAILURE ? "憑證檢查失敗" : "網路錯誤"; return std::string(m) + "（" + where + " " + std::to_string(e) + "）"; }

static HttpResult request(const wchar_t* verb, const std::string& url, const std::vector<std::string>& headers, const std::string& body, ChunkFn fn, void* ctx, int timeoutMs) {
  HttpResult r; double t0 = nowSec(); std::wstring u = A2W(url);
  URL_COMPONENTS c; memset(&c, 0, sizeof c); c.dwStructSize = sizeof c; wchar_t host[256], path[2048]; c.lpszHostName = host; c.dwHostNameLength = 256; c.lpszUrlPath = path; c.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) { r.err = "網址格式錯誤"; return r; }
  if (c.nScheme != INTERNET_SCHEME_HTTPS) {       // 金鑰只走 HTTPS；純 HTTP 僅允許本機
    std::wstring h = host; if (h != L"127.0.0.1" && h != L"localhost" && h != L"[::1]") { r.err = "為保護金鑰，只允許 https（本機除外）"; return r; } }
  if (!session()) { r.err = werr("open"); return r; }
  HINTERNET con = WinHttpConnect(session(), host, c.nPort, 0); if (!con) { r.err = werr("connect"); return r; }
  HINTERNET q = WinHttpOpenRequest(con, verb, path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (!q) { r.err = werr("request"); WinHttpCloseHandle(con); return r; }
  WinHttpSetTimeouts(q, 4000, 4000, 4000, timeoutMs);
  DWORD red = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; WinHttpSetOption(q, WINHTTP_OPTION_REDIRECT_POLICY, &red, sizeof red);   // 不跟隨轉址，避免金鑰外流
  std::wstring hs; for (auto& h : headers) hs += A2W(h) + L"\r\n";
  if (!WinHttpSendRequest(q, hs.c_str(), DWORD(-1), body.empty() ? nullptr : (void*)body.data(), DWORD(body.size()), DWORD(body.size()), 0) || !WinHttpReceiveResponse(q, nullptr)) { r.err = werr("send"); WinHttpCloseHandle(q); WinHttpCloseHandle(con); r.total = nowSec() - t0; return r; }
  DWORD st = 0, sz = sizeof st; WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &st, &sz, nullptr); r.status = int(st);
  auto hv = [&](const wchar_t* n) { wchar_t b[64]; DWORD z = sizeof b; return WinHttpQueryHeaders(q, WINHTTP_QUERY_CUSTOM, n, b, &z, nullptr) ? _wtol(b) : 0L; };
  r.retryAfter = hv(L"retry-after"); r.rpm = hv(L"anthropic-ratelimit-requests-limit");
  char b[8192]; DWORD n = 0; bool first = true;
  while (true) {
    if (!WinHttpReadData(q, b, sizeof b, &n)) { r.err = werr("read"); break; }
    if (!n) break;
    if (first) { r.ttft = nowSec() - t0; first = false; }
    if (st == 200 && fn) { if (!fn(ctx, b, n)) break; } else if (r.body.size() < (4u << 20)) r.body.append(b, n);
  }
  r.total = nowSec() - t0; WinHttpCloseHandle(q); WinHttpCloseHandle(con); return r;
}
HttpResult httpPost(const std::string& url, const std::vector<std::string>& h, const std::string& body, ChunkFn fn, void* ctx, int t) { return request(L"POST", url, h, body, fn, ctx, t); }
HttpResult httpGet(const std::string& url, const std::vector<std::string>& h, int t) { return request(L"GET", url, h, "", nullptr, nullptr, t); }
