// 準確率實測：模擬各種打法，計算字正確率與整句全對率
// 用法：bench model.dat file.tsv [模式...]   模式：tone notone mixed initial toneerr
#include "../engine/decoder.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <algorithm>
using namespace ss;
struct Item { std::u16string s; std::vector<int> r; };
static int editDist(const std::u16string& a, const std::u16string& b) {
  std::vector<int> p(b.size() + 1), q(b.size() + 1);
  for (size_t j = 0; j <= b.size(); j++) p[j] = int(j);
  for (size_t i = 1; i <= a.size(); i++) { q[0] = int(i); for (size_t j = 1; j <= b.size(); j++) q[j] = std::min({p[j] + 1, q[j - 1] + 1, p[j - 1] + (a[i - 1] != b[j - 1])}); std::swap(p, q); }
  return p[b.size()];
}
int main(int c, char** v) {
  Model m; std::string err; if (!m.open(v[1], &err)) { fprintf(stderr, "%s\n", err.c_str()); return 1; }
  UserModel um(m); Decoder d(m, &um);
  std::vector<Item> items; { std::ifstream f(v[2]); std::string l; while (std::getline(f, l)) { size_t t = l.find('\t'); Item it; it.s = toUtf16(l.substr(0, t)); const char* p = l.c_str() + t; char* e; while (true) { long x = strtol(p, &e, 10); if (e == p) break; it.r.push_back(int(x)); p = e; } items.push_back(it); } }
  for (int i = 3; i < c; i++) if (!strncmp(v[i], "-p", 2)) {   // -p名稱=值
    std::string a = v[i] + 2; size_t q = a.find('='); float x = float(atof(a.c_str() + q + 1)); a = a.substr(0, q); Tuning& t = tune();
    if (a == "c_abbr_syllabic") t.c_abbr_syllabic = x;
    if (a == "c_abbr_med") t.c_abbr_med = x;
    if (a == "c_abbr_med_free") t.c_abbr_med_free = x;
    if (a == "c_skip_med") t.c_skip_med = x;
    if (a == "c_skip_med_free") t.c_skip_med_free = x;
    if (a == "c_toned_abbr") t.c_toned_abbr = x;
    if (a == "c_split") t.c_split = x;
    if (a == "c_split_toned") t.c_split_toned = x;
    if (a == "c_fz_neutral") t.c_fz_neutral = x;
    if (a == "c_fz_tone") t.c_fz_tone = x;
    if (a == "c_fz_en") t.c_fz_en = x;
    if (a == "c_fz_zh") t.c_fz_zh = x;
    if (a == "c_raw") t.c_raw = x;
  }
  std::vector<std::string> modes; bool show = false, fast = false, nofz = false; int lim = 0; const char* base = nullptr;
  for (int i = 3; i < c; i++) { if (!strcmp(v[i], "-v")) show = true; else if (!strcmp(v[i], "-f")) fast = true; else if (!strncmp(v[i], "-n", 2)) lim = atoi(v[i] + 2); else if (!strncmp(v[i], "-o", 2)) base = v[i] + 2; else if (!strncmp(v[i], "-p", 2)) {} else if (!strcmp(v[i], "-xfz")) nofz = true; else modes.push_back(v[i]); }
  if (modes.empty()) modes = {"tone", "notone", "mixed", "initial"};
  if (lim && int(items.size()) > lim) items.resize(size_t(lim));
  for (auto& mode : modes) {
    if (mode == "ghost") {                     // 本機灰字：每個詞界之後的預測，與實際下文比對
      for (float th : {0.3f, 0.42f, 0.5f, 0.6f, 0.7f, 0.8f}) {
        long pos = 0, sh[2] = {0, 0}, fi[2] = {0, 0}, fu[2] = {0, 0};
        for (auto& it : items) {
          for (size_t p = 1; p < it.s.size(); p++) {
            if (!isHan(it.s[p - 1])) continue;
            std::vector<Word> path; size_t i = 0;
            while (i < p) { if (!isHan(it.s[i])) { Word w; w.id = -1; w.text = it.s.substr(i, 1); path.push_back(w); i++; continue; } size_t j = i; while (j < p && isHan(it.s[j])) j++; for (int w : d.segment(it.s.substr(i, j - i))) { Word x; x.id = w; x.text = d.wordText(w); path.push_back(x); } i = j; }
            pos++; float cf; std::u16string gst = d.predict(path, LmState(), th, 8, &cf); if (gst.empty()) continue;
            int ty = cf < 0 ? 1 : 0; sh[ty]++; size_t k = 0; while (k < gst.size() && p + k < it.s.size() && gst[k] == it.s[p + k]) k++;
            if (k > 0) fi[ty]++;
            if (k == gst.size()) fu[ty]++;
          }
        }
        printf("ghost th=%.2f 字位 %ld | 補完詞 顯示%.1f%% 首字對%.0f%% 全對%.0f%% | 下一詞 顯示%.1f%% 首字對%.0f%% 全對%.0f%%\n", double(th), pos, 100.0 * sh[0] / pos, 100.0 * fi[0] / std::max(1L, sh[0]), 100.0 * fu[0] / std::max(1L, sh[0]), 100.0 * sh[1] / pos, 100.0 * fi[1] / std::max(1L, sh[1]), 100.0 * fu[1] / std::max(1L, sh[1]));
      }
      continue;
    }
    if (mode.compare(0, 4, "abbr") == 0) {     // 在正確前文下，只用聲母打一個詞，看目標詞排第幾
      long n = 0, r1 = 0, r3 = 0, r5 = 0, r9 = 0, keys = 0, chars = 0; DecodeOptions o; o.spaceTone = 2.f;
      for (auto& it : items) {
        size_t hi = 0, i = 0; LmState st;
        while (i < it.s.size()) {
          if (!isHan(it.s[i])) { st = d.advance(st, it.s.substr(i, 1)); i++; continue; }
          size_t j = i; while (j < it.s.size() && isHan(it.s[j])) j++;
          size_t pos = i;
          for (int w : d.segment(it.s.substr(i, j - i))) {
            std::u16string t = d.wordText(w); size_t L = t.size();
            if (L >= 2) {
              std::vector<Key> k;
              for (size_t q = 0; q < L; q++) { Syl y = sylDecode(it.r[hi + q]); Key z; if (y.i) { z.t = K_INI; z.v = y.i; } else if (y.m) { z.t = K_MED; z.v = y.m; } else { z.t = K_FIN; z.v = y.f; } k.push_back(z);
                if (mode == "abbr1" && q == 0) { if (y.i && y.m) { z.t = K_MED; z.v = y.m; k.push_back(z); } if ((y.i || y.m) && y.f) { z.t = K_FIN; z.v = y.f; k.push_back(z); } } }
              d.decode(k, {}, st, o);
              auto c = d.candidates(0, int(k.size()), st, {});
              int rank = 99; for (size_t q = 0; q < c.size() && q < 50; q++) if (c[q].text == t) { rank = int(q) + 1; break; }
              n++; r1 += rank <= 1; r3 += rank <= 3; r5 += rank <= 5; r9 += rank <= 9; keys += long(k.size()); chars += long(L);
              if (show && rank > 9) printf("  %s 第%d ← %s\n", toUtf8(t).c_str(), rank, c.empty() ? "-" : toUtf8(c[0].text).c_str());
            }
            LmState ns; m.score(st, w < 0 ? 0 : w, &ns); st = ns; hi += L; pos += L;
          }
          i = j;
        }
      }
      printf("%-8s 詞 %ld 個  第1名 %.1f%%  前3 %.1f%%  前5 %.1f%%  前9 %.1f%%  每字 %.2f 鍵\n", mode.c_str(), n, 100.0 * r1 / n, 100.0 * r3 / n, 100.0 * r5 / n, 100.0 * r9 / n, double(keys) / chars);
      continue;
    }
    std::mt19937 rng(7); std::uniform_real_distribution<double> U(0, 1);
    long tot = 0, er = 0, ok = 0, keysN = 0; double us = 0, mxus = 0; long presses = 0;
    DecodeOptions o; o.spaceTone = (mode == "tone" || mode == "toneerr") ? 6.5f : 2.0f;
    if (nofz) o.fuzzyTone = o.fuzzyEn = false;
    FILE* fo = base ? fopen((std::string(base) + "." + mode).c_str(), "w") : nullptr;
    for (auto& it : items) {
      std::vector<Key> k; size_t ri = 0; bool prevHan = false;
      for (char16_t ch : it.s) {
        if (!isHan(ch)) { Key q; q.t = K_LIT; q.ch = ch; k.push_back(q); prevHan = false; continue; }
        Syl y = sylDecode(it.r[ri++]);
        auto sym = [&](int t, int val) { if (val) { Key q; q.t = uint8_t(t); q.v = uint8_t(val); k.push_back(q); keysN++; } };
        bool full = mode == "tone" || mode == "toneerr" || mode == "notone" || (mode == "mixed" && (!prevHan || U(rng) < 0.5));
        if (full) { sym(K_INI, y.i); sym(K_MED, y.m); sym(K_FIN, y.f); }
        else if (y.i) sym(K_INI, y.i); else if (y.m) sym(K_MED, y.m); else sym(K_FIN, y.f);
        if (mode == "tone" || mode == "toneerr") {
          int t = y.t; if (mode == "toneerr" && U(rng) < 0.05) t = 1 + int(U(rng) * 4);
          Key q; if (t == 1) q.t = K_END; else { q.t = K_TONE; q.v = uint8_t(t); } k.push_back(q); keysN++;
        }
        prevHan = true;
      }
      // 模擬逐鍵輸入（量測每鍵延遲）
      std::vector<Key> inc;
      if (fast) { d.decode(k, {}, LmState(), o); presses++; }
      else for (auto& q : k) { inc.push_back(q); auto t0 = std::chrono::steady_clock::now(); d.decode(inc, {}, LmState(), o); double t = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count(); us += t; mxus = std::max(mxus, t); presses++; }
      std::u16string out; for (auto& w : d.best()) out += w.text;
      std::u16string a, b; for (auto ch : it.s) if (isHan(ch)) a += ch; for (auto ch : out) if (isHan(ch) || (ch >= 0x3105 && ch <= 0x3129)) b += ch;
      int e = editDist(a, b); tot += long(a.size()); er += e; ok += e == 0;
      if (fo) fprintf(fo, "%d\t%s\t%s\n", e, toUtf8(it.s).c_str(), toUtf8(out).c_str());
      if (show && e) printf("  ✗ %s\n    %s\n", toUtf8(it.s).c_str(), toUtf8(out).c_str());
    }
    if (fo) fclose(fo);
    printf("%-8s 字正確率 %.2f%%  整句全對 %.1f%%  (%zu 句 %ld 字)  每字 %.2f 鍵  每鍵平均 %.2f ms 最慢 %.1f ms\n", mode.c_str(), 100.0 * (tot - er) / tot, 100.0 * ok / items.size(), items.size(), tot, double(keysN) / tot, us / presses / 1000, mxus / 1000);
    fflush(stdout);
  }
}
