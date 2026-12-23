#include "zhuyin.h"
namespace ss {
// 每列： 按鍵字元 + 對應注音（UTF-16）
static const char16_t* DACHEN = u"1ㄅ2ㄉ3ˇ4ˋ5ㄓ6ˊ7˙8ㄚ9ㄞ0ㄢ-ㄦqㄆwㄊeㄍrㄐtㄔyㄗuㄧiㄛoㄟpㄣaㄇsㄋdㄎfㄑgㄕhㄘjㄨkㄜlㄠ;ㄤzㄈxㄌcㄏvㄒbㄖnㄙmㄩ,ㄝ.ㄡ/ㄥ";
static const char16_t* ETEN = u"bㄅpㄆmㄇfㄈdㄉtㄊnㄋlㄌvㄍkㄎhㄏgㄐ7ㄑcㄒ,ㄓ.ㄔ/ㄕjㄖ;ㄗ'ㄘsㄙaㄚoㄛrㄜwㄝiㄞqㄟzㄠyㄡ8ㄢ9ㄣ0ㄤ-ㄥ=ㄦeㄧxㄨuㄩ1˙2ˊ3ˇ4ˋ";

bool layoutKey(Layout lay, char c, Key* out) {
  static Key tab[2][128];
  static bool init = false;
  if (!init) {
    const char16_t* L[2] = {DACHEN, ETEN};
    for (int k = 0; k < 2; k++)
      for (const char16_t* p = L[k]; p[0]; p += 2) { Key q; if (charToKey(p[1], &q)) tab[k][p[0] & 127] = q; }
    init = true;
  }
  if (c <= 0) return false;
  if (c >= 'A' && c <= 'Z') c = char(c + 32);
  const Key& k = tab[lay][int(c) & 127];
  if (!k.t) return false;
  *out = k;
  return true;
}

char keyChar(Layout lay, uint8_t code) {
  static char tab[2][256]; static bool init = false;
  if (!init) { for (int k = 0; k < 2; k++) { for (int c = 33; c < 127; c++) { if (c >= 'A' && c <= 'Z') continue; Key q; if (layoutKey(Layout(k), char(c), &q)) tab[k][keyCode(q)] = char(c); } Key e; e.t = K_END; tab[k][keyCode(e)] = ' '; } init = true; }
  return tab[lay][code];
}
bool nearKeys(Layout lay, uint8_t a, uint8_t b) {
  static uint8_t tab[2][256][32]; static bool init = false;
  if (!init) {
    static const char* ROW[4] = {"1234567890-=", "qwertyuiop[]", "asdfghjkl;'", "zxcvbnm,./"}; static const float OFF[4] = {0.f, 0.5f, 0.75f, 1.25f};
    float x[128]; int y[128]; for (int i = 0; i < 128; i++) y[i] = -9, x[i] = 0;
    for (int r = 0; r < 4; r++) for (int i = 0; ROW[r][i]; i++) { x[int(ROW[r][i])] = OFF[r] + float(i); y[int(ROW[r][i])] = r; }
    for (int k = 0; k < 2; k++) for (int p = 1; p < 256; p++) for (int q = 1; q < 256; q++) {
      char u = keyChar(Layout(k), uint8_t(p)), v = keyChar(Layout(k), uint8_t(q)); if (!u || !v || u == ' ' || v == ' ' || u == v) continue;
      float dx = x[int(u)] - x[int(v)]; if (dx < 0) dx = -dx; int dy = y[int(u)] - y[int(v)]; if (dy < 0) dy = -dy;
      if ((dy == 0 && dx < 1.1f) || (dy == 1 && dx < 0.8f)) tab[k][p][q >> 3] = uint8_t(tab[k][p][q >> 3] | (1 << (q & 7)));
    }
    init = true;
  }
  return (tab[lay][a][b >> 3] >> (b & 7)) & 1;
}

std::string toUtf8(const std::u16string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t u = s[i];
    if (u >= 0xD800 && u < 0xDC00 && i + 1 < s.size()) { u = 0x10000 + ((u - 0xD800) << 10) + (s[++i] - 0xDC00); }
    if (u < 0x80) o += char(u);
    else if (u < 0x800) { o += char(0xC0 | (u >> 6)); o += char(0x80 | (u & 63)); }
    else if (u < 0x10000) { o += char(0xE0 | (u >> 12)); o += char(0x80 | ((u >> 6) & 63)); o += char(0x80 | (u & 63)); }
    else { o += char(0xF0 | (u >> 18)); o += char(0x80 | ((u >> 12) & 63)); o += char(0x80 | ((u >> 6) & 63)); o += char(0x80 | (u & 63)); }
  }
  return o;
}
std::u16string toUtf16(const std::string& s) {
  std::u16string o;
  size_t i = 0, n = s.size();
  while (i < n) {
    unsigned char c = (unsigned char)s[i];
    uint32_t u; int k;
    if (c < 0x80) { u = c; k = 1; }
    else if (c >= 0xC2 && c < 0xE0) { u = c & 31; k = 2; }
    else if (c >= 0xE0 && c < 0xF0) { u = c & 15; k = 3; }
    else if (c >= 0xF0 && c < 0xF5) { u = c & 7; k = 4; }
    else { o += char16_t(0xFFFD); i++; continue; }
    if (i + k > n) { o += char16_t(0xFFFD); break; }
    bool bad = false;
    for (int j = 1; j < k; j++) { unsigned char d = (unsigned char)s[i + j]; if ((d & 0xC0) != 0x80) { bad = true; break; } u = (u << 6) | (d & 63); }
    if (bad) { o += char16_t(0xFFFD); i++; continue; }
    if (u < 0x10000) { if (u >= 0xD800 && u < 0xE000) u = 0xFFFD; o += char16_t(u); }
    else if (u < 0x110000) { u -= 0x10000; o += char16_t(0xD800 + (u >> 10)); o += char16_t(0xDC00 + (u & 1023)); }
    i += k;
  }
  return o;
}
}  // namespace ss
