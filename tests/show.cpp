// 手動觀察：把大千鍵盤字串餵入並印出畫面。特殊鍵：\n Enter、\b 退格、^ ←、v ↓（以 {} 包住）
#include "../engine/composer.h"
#include <cstdio>
using namespace ss;
int main(int c, char** v) {
  Model m; std::string e; m.open(v[1], &e); UserModel u(m); Settings cfg; Session s(m, &u, &cfg); std::u16string out;
  for (int i = 2; i < c; i++) {
    std::string t = v[i];
    for (size_t k = 0; k < t.size(); k++) {
      KeyInput q; if (t[k] == '{') { size_t z = t.find('}', k); std::string n = t.substr(k + 1, z - k - 1); k = z; q.vk = n == "L" ? VK_LEFT_ : n == "D" ? VK_DOWN_ : n == "U" ? VK_UP_ : n == "T" ? VK_TAB_ : n == "B" ? VK_BACK_ : n == "R" ? VK_RIGHT_ : VK_RETURN_; } else { q.ch = char16_t(t[k]); q.vk = t[k] == ' ' ? VK_SPACE_ : t[k]; q.shift = t[k] == '<' || t[k] == '?'; }
      s.onKey(q, &out);
    }
    const View& w = s.view(); printf("%-28s 組字[%s] 灰字[%s]%d", v[i], toUtf8(w.preedit).c_str(), toUtf8(w.ghost).c_str(), w.ghostSrc); if (w.candOpen) { printf(" 候選:"); for (auto& x : w.cands) printf(" %s", toUtf8(x).c_str()); } if (!w.hints.empty()) { printf(" 提示:"); for (auto& x : w.hints) printf(" %s", toUtf8(x).c_str()); } if (!out.empty()) printf(" 送出[%s]", toUtf8(out).c_str()); out.clear(); puts(""); s.reset();
  }
}
