// 檢查一批「詞 注音 注音…」打出來對不對：wordcheck model.dat < 清單（只印出錯的；加 -v 全印）
#include "../engine/composer.h"
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
using namespace ss;
int main(int argc, char** argv) {
  Model m; std::string e; if (!m.open(argv[1], &e)) { puts(e.c_str()); return 1; }
  bool v = argc > 2 && !strcmp(argv[2], "-v"); Settings cfg; UserModel u(m); int n = 0, ok = 0; std::string l;
  while (std::getline(std::cin, l)) {
    std::istringstream is(l); std::string w, z; if (!(is >> w) || w[0] == '#') continue;
    Session s(m, &u, &cfg); std::u16string out; std::string zs;
    auto press = [&](int vk, char16_t ch) { KeyInput k; k.vk = vk; k.ch = ch; s.onKey(k, &out); };
    while (is >> z) {
      zs += z + " "; bool tone = false;
      for (char16_t c : toUtf16(z)) for (int a = 33; a < 127; a++) { if (a >= 'A' && a <= 'Z') continue; Key k; if (!layoutKey(cfg.layout, char(a), &k)) continue; if (symChar(k) == c) { press(a >= 'a' && a <= 'z' ? a - 32 : 0xBA, char16_t(a)); tone = k.t == K_TONE; break; } }
      if (!tone) press(0x20, ' ');
    }
    std::string r = toUtf8(out + s.view().preedit); n++; bool g = r == w; ok += g; if (!g || v) printf("%s %s（%s）→ %s\n", g ? "  " : "✗ ", w.c_str(), zs.c_str(), r.c_str());
  }
  printf("%d/%d\n", ok, n);
}
