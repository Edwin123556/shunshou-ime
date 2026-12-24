#include "app.h"
#include <wincrypt.h>
#include <shlobj.h>
#include <cstdio>

bool readFile(const std::wstring& p, std::string* d) {
  HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER sz; GetFileSizeEx(h, &sz); if (sz.QuadPart > (64 << 20)) { CloseHandle(h); return false; }
  d->resize(size_t(sz.QuadPart)); DWORD r = 0; BOOL ok = d->empty() || ReadFile(h, &(*d)[0], DWORD(d->size()), &r, nullptr); CloseHandle(h); d->resize(r); return ok != 0;
}
bool writeFile(const std::wstring& p, const std::string& d) {      // 先寫暫存檔再換名，避免寫到一半斷電
  std::wstring t = p + L".tmp";
  HANDLE h = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD w = 0; BOOL ok = WriteFile(h, d.data(), DWORD(d.size()), &w, nullptr) && w == d.size(); FlushFileBuffers(h); CloseHandle(h);
  if (!ok) { DeleteFileW(t.c_str()); return false; }
  return MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::string dpapi(const std::string& in, bool protect) {
  if (in.empty()) return "";
  DATA_BLOB a{DWORD(in.size()), (BYTE*)in.data()}, b{0, nullptr};
  static const char E[] = "ShunShouIME"; DATA_BLOB ent{sizeof E, (BYTE*)E};
  BOOL ok = protect ? CryptProtectData(&a, L"ShunShou", &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b) : CryptUnprotectData(&a, nullptr, &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b);
  if (!ok) return "";
  std::string o((char*)b.pbData, b.cbData); LocalFree(b.pbData); return o;
}
static std::string hex(const std::string& s) { static const char* H = "0123456789abcdef"; std::string o; for (unsigned char c : s) { o += H[c >> 4]; o += H[c & 15]; } return o; }
static std::string unhex(const std::string& s) { std::string o; auto v = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; }; for (size_t i = 0; i + 1 < s.size(); i += 2) o += char(v(s[i]) << 4 | v(s[i + 1])); return o; }

bool loadConfig() {
  std::string d; if (!readFile(g.dataDir + L"\\config.json", &d)) return false;
  ss::JVal j; if (!ss::jsonParse(d, &j)) return false;
  Config c; auto& s = c.s;
#define B(f, k) f = j[k].boolean(f)
#define I(f, k, lo, hi) { double x = j[k].num(f); f = int(x < lo ? lo : x > hi ? hi : x); }
#define S(f, k) if (j[k].t == ss::JVal::STR) f = j[k].s
  { int l = int(j["layout"].num(0)); s.layout = l == 1 ? ss::LAYOUT_ETEN : ss::LAYOUT_DACHEN; }
  I(s.perPage, "perPage", 5, 9); B(s.candFull, "candFull"); B(s.ghostLocal, "ghostLocal"); B(s.learn, "learn"); B(s.jumpEnd, "jumpEnd"); B(s.fuzzyTone, "fuzzyTone"); B(s.fuzzyEn, "fuzzyEn"); B(s.fuzzyZh, "fuzzyZh");
  B(s.hintBar, "hintBar"); B(s.fixTypos, "fixTypos"); B(s.msPunct, "msPunct"); B(s.autoPunct, "autoPunct"); B(s.aiCorrect, "aiCorrect"); B(s.aiGhost, "aiGhost"); B(s.afterCommit, "afterCommit"); I(s.maxLen, "maxLen", 16, 120);
  I(c.engine, "engine", 0, 4); S(c.claudeModel, "claudeModel"); S(c.geminiModel, "geminiModel"); S(c.claudeUrl, "claudeUrl"); S(c.geminiUrl, "geminiUrl"); S(c.localUrl, "localUrl"); S(c.localModel, "localModel");
  I(c.delayMs, "delayMs", 80, 3000); I(c.minGapMs, "minGapMs", 100, 10000); c.capUsd = j["capUsd"].num(c.capUsd); c.priceIn = j["priceIn"].num(c.priceIn); c.priceOut = j["priceOut"].num(c.priceOut);
  I(c.geminiDay, "geminiDay", 0, 1000000); I(c.geminiMin, "geminiMin", 1, 10000); I(c.claudeMin, "claudeMin", 1, 10000); B(c.sendBefore, "sendBefore"); I(c.fontPx, "fontPx", 12, 40); I(c.ghostStyle, "ghostStyle", 0, 1); I(c.enKey, "enKey", 0, 3); S(c.blockApps, "blockApps");
#undef B
#undef I
#undef S
  { int a = 0, b = 0; std::string v = j["version"].str(); if (!v.empty() && sscanf(v.c_str(), "%d.%d", &a, &b) == 2 && a == 0 && b < 4) s.aiGhost = s.ghostLocal = s.afterCommit = false; }      // 0.4 起灰字預設關閉（很少用到），想用再開
  // 平常以 DPAPI 加密保存；手動編輯時可寫成 "plain:金鑰"，下次儲存會自動加密
  auto key = [&](const char* k) { std::string v = j[k].str(); return v.compare(0, 6, "plain:") == 0 ? v.substr(6) : dpapi(unhex(v), false); };
  c.claudeKey = key("claudeKey"); c.geminiKey = key("geminiKey");
  g.cfg = c;
  std::string u; if (readFile(g.dataDir + L"\\usage.json", &u) && ss::jsonParse(u, &j)) { g.use.month = j["month"].str(); g.use.day = j["day"].str(); g.use.usd = j["usd"].num(); g.use.claudeCalls = long(j["claudeCalls"].num()); g.use.geminiCalls = long(j["geminiCalls"].num()); g.use.tokIn = long(j["tokIn"].num()); g.use.tokOut = long(j["tokOut"].num()); }
  return true;
}

bool saveConfig() {
  const Config& c = g.cfg; const auto& s = c.s; std::string o = "{\n";
  auto b = [&](const char* k, bool v) { o += std::string("  \"") + k + "\": " + (v ? "true" : "false") + ",\n"; };
  auto n = [&](const char* k, double v) { char t[64]; snprintf(t, sizeof t, "%.10g", v); o += std::string("  \"") + k + "\": " + t + ",\n"; };
  auto q = [&](const char* k, const std::string& v) { o += std::string("  \"") + k + "\": " + ss::jsonStr(v) + ",\n"; };
  n("layout", s.layout); n("perPage", s.perPage); b("candFull", s.candFull); b("ghostLocal", s.ghostLocal); b("learn", s.learn); b("jumpEnd", s.jumpEnd); b("fuzzyTone", s.fuzzyTone); b("fuzzyEn", s.fuzzyEn); b("fuzzyZh", s.fuzzyZh); b("hintBar", s.hintBar); b("fixTypos", s.fixTypos); b("msPunct", s.msPunct); b("autoPunct", s.autoPunct);
  b("aiCorrect", s.aiCorrect); b("aiGhost", s.aiGhost); b("afterCommit", s.afterCommit); n("maxLen", s.maxLen); n("engine", c.engine); q("claudeModel", c.claudeModel); q("geminiModel", c.geminiModel); q("claudeUrl", c.claudeUrl); q("geminiUrl", c.geminiUrl);
  q("localUrl", c.localUrl); q("localModel", c.localModel); n("delayMs", c.delayMs); n("minGapMs", c.minGapMs); n("capUsd", c.capUsd); n("priceIn", c.priceIn); n("priceOut", c.priceOut); n("geminiDay", c.geminiDay); n("geminiMin", c.geminiMin); n("claudeMin", c.claudeMin);
  b("sendBefore", c.sendBefore); n("fontPx", c.fontPx); n("ghostStyle", c.ghostStyle); n("enKey", c.enKey); q("blockApps", c.blockApps); q("claudeKey", hex(dpapi(c.claudeKey, true))); q("geminiKey", hex(dpapi(c.geminiKey, true)));
  o += "  \"version\": \"" APP_VERSION_A "\"\n}\n";
  return writeFile(g.dataDir + L"\\config.json", o);
}
void saveUsage() {       // 只在有變動時寫；寫檔時不持有鎖，免得硬碟慢時卡住打字
  static std::string last; char t[400];
  { std::lock_guard<std::recursive_mutex> l(g.mx);
    snprintf(t, sizeof t, "{\"month\":\"%s\",\"day\":\"%s\",\"usd\":%.6f,\"claudeCalls\":%ld,\"geminiCalls\":%ld,\"tokIn\":%ld,\"tokOut\":%ld}\n", g.use.month.c_str(), g.use.day.c_str(), g.use.usd, g.use.claudeCalls, g.use.geminiCalls, g.use.tokIn, g.use.tokOut);
    if (last == t) return; last = t; }
  writeFile(g.dataDir + L"\\usage.json", t);
}
// 固定常用語：另存一個加密檔，換回舊版也不會不見。每筆是「代號 0x1F 內容 0x1E」
void loadPhrases() {
  std::string d; if (!readFile(g.dataDir + L"\\phrases.dat", &d)) return;
  const std::string p = dpapi(d, false);
  if (p.empty()) { CopyFileW((g.dataDir + L"\\phrases.dat").c_str(), (g.dataDir + L"\\phrases.bad").c_str(), FALSE); return; }
  std::vector<std::pair<std::u16string, std::u16string>> v;
  for (size_t i = 0; i < p.size();) { size_t e = p.find('\x1e', i); if (e == std::string::npos) break; size_t m = p.find('\x1f', i); if (m != std::string::npos && m < e) v.push_back({ss::toUtf16(p.substr(i, m - i)), ss::toUtf16(p.substr(m + 1, e - m - 1))}); i = e + 1; }
  g.cfg.s.phrases = v;
}
bool savePhrases() {
  std::string p = "\x1e"; { std::lock_guard<std::recursive_mutex> l(g.mx); for (auto& x : g.cfg.s.phrases) p += ss::toUtf8(x.first) + '\x1f' + ss::toUtf8(x.second) + '\x1e'; }
  const std::string e = dpapi(p, true); return !e.empty() && writeFile(g.dataDir + L"\\phrases.dat", e);
}
void loadUser() { std::string d; if (readFile(g.dataDir + L"\\user.dat", &d)) { std::string p = dpapi(d, false); if (!p.empty()) g.user->deserialize(p); else CopyFileW((g.dataDir + L"\\user.dat").c_str(), (g.dataDir + L"\\user.bad").c_str(), FALSE); } }
void saveUser(bool force) {
  std::string blob; { std::lock_guard<std::recursive_mutex> l(g.mx); if (!g.user || (!g.user->dirty() && !force)) return; blob = g.user->serialize(); g.user->clean(); }
  std::string e = dpapi(blob, true); if (!e.empty()) writeFile(g.dataDir + L"\\user.dat", e);
}
