#include <cmath>
#include "model.h"
#include <algorithm>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ss {
Model::~Model() {
#ifdef _WIN32
  if (map_) UnmapViewOfFile(map_);
  if (hMap_) CloseHandle(hMap_);
  if (hFile_ && hFile_ != INVALID_HANDLE_VALUE) CloseHandle(hFile_);
#else
  if (map_) munmap(map_, mapLen_);
#endif
}

bool Model::open(const char* path, std::string* err) {
#ifdef _WIN32
  std::u16string w = toUtf16(path);
  hFile_ = CreateFileW((const wchar_t*)w.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (hFile_ == INVALID_HANDLE_VALUE) { hFile_ = nullptr; if (err) *err = "cannot open model"; return false; }
  LARGE_INTEGER sz; GetFileSizeEx(hFile_, &sz); mapLen_ = size_t(sz.QuadPart);
  hMap_ = CreateFileMappingW(hFile_, nullptr, PAGE_READONLY, 0, 0, nullptr);
  if (!hMap_) { if (err) *err = "cannot map model"; return false; }
  map_ = MapViewOfFile(hMap_, FILE_MAP_READ, 0, 0, 0);
  if (!map_) { if (err) *err = "cannot map model view"; return false; }
#else
  int fd = ::open(path, O_RDONLY);
  if (fd < 0) { if (err) *err = "cannot open model"; return false; }
  struct stat st; fstat(fd, &st); mapLen_ = size_t(st.st_size);
  map_ = mmap(nullptr, mapLen_, PROT_READ, MAP_PRIVATE, fd, 0);
  ::close(fd);
  if (map_ == MAP_FAILED) { map_ = nullptr; if (err) *err = "mmap failed"; return false; }
#endif
  return attach(map_, mapLen_, err);
}

void Model::warm() const {
  if (!map_ || !mapLen_) return;
#ifdef _WIN32
  struct { void* p; SIZE_T n; } r = {const_cast<void*>(map_), mapLen_};                     // Windows 8 以上：一次整批讀，傳統硬碟也快
  typedef BOOL(WINAPI * Fn)(HANDLE, ULONG_PTR, void*, ULONG);
  static const Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "PrefetchVirtualMemory");
  if (fn) fn(GetCurrentProcess(), 1, &r, 0);
#endif
  const volatile unsigned char* b = (const volatile unsigned char*)map_; unsigned x = 0; for (size_t i = 0; i < mapLen_; i += 4096) x += b[i];
  (void)x;
}

bool Model::attach(const void* p, size_t n, std::string* err) {
  auto fail = [&](const char* m) { if (err) *err = m; h_ = nullptr; return false; };
  if (n < sizeof(ModelHeader)) return fail("model too small");
  h_ = (const ModelHeader*)p;
  if (memcmp(h_->magic, MODEL_MAGIC, 8) != 0) return fail("bad model magic");
  if (h_->fileSize != n) return fail("model truncated");
  const uint64_t need[14] = {(uint64_t(h_->nWords) + 1) * 4, uint64_t(h_->nPool) * 2, uint64_t(h_->nWords) * 4, uint64_t(h_->nWords) * 4,
                             (uint64_t(h_->nWords) + 1) * 4, uint64_t(h_->nBi) * 4, uint64_t(h_->nBi) * 2, (uint64_t(h_->nBi) + 1) * 4,
                             uint64_t(h_->nTri) * 4, uint64_t(h_->nSyl) * 2, uint64_t(h_->nNodes) * 2, (uint64_t(h_->nNodes) + 1) * 4,
                             (uint64_t(h_->nNodes) + 1) * 4, uint64_t(h_->nEntries) * 4};
  for (int i = 0; i < 14; i++)
    if (h_->len[i] != need[i] || h_->off[i] > n || h_->off[i] + h_->len[i] > n) return fail("model section corrupt");
  const char* b = (const char*)p;
#define SEC(T, k) (const T*)(b + h_->off[k])
  wo_ = SEC(uint32_t, SEC_WOFF); pool_ = SEC(uint16_t, SEC_POOL); up_ = SEC(float, SEC_UPROB); ub_ = SEC(float, SEC_UBOW);
  bst_ = SEC(uint32_t, SEC_BSTART); bk_ = SEC(uint32_t, SEC_BKEY); bb_ = SEC(uint16_t, SEC_BBOW); tst_ = SEC(uint32_t, SEC_TSTART);
  tk_ = SEC(uint32_t, SEC_TKEY); syl_ = SEC(uint16_t, SEC_SYL); ns_ = SEC(uint16_t, SEC_NSYL); nc_ = SEC(uint32_t, SEC_NCHILD);
  ne_ = SEC(uint32_t, SEC_NENTRY); en_ = SEC(uint32_t, SEC_ENTRY);
  if (h_->len[SEC_PMASS] == (uint64_t(h_->nWords) + 2) * 2 && h_->len[SEC_PSTART] == (uint64_t(h_->nWords) + 1) * 4 && h_->off[SEC_PMASS] + h_->len[SEC_PMASS] <= n && h_->off[SEC_PSTART] + h_->len[SEC_PSTART] <= n && h_->off[SEC_PKEY] <= n && h_->len[SEC_PKEY] <= n - h_->off[SEC_PKEY]) {
    pm_ = SEC(uint16_t, SEC_PMASS); ps_ = SEC(uint32_t, SEC_PSTART); pk_ = SEC(uint32_t, SEC_PKEY); memcpy(&pTot_, pm_ + h_->nWords, 4); if (uint64_t(ps_[h_->nWords]) * 4 != h_->len[SEC_PKEY]) return fail("pair section corrupt"); }
#undef SEC
  sylIdx_.assign(8192, -1);
  for (uint32_t i = 0; i < h_->nSyl; i++) if (syl_[i] < 8192) sylIdx_[syl_[i]] = int16_t(i);
  rootChild_.assign(h_->nSyl, -1);
  for (uint32_t c = nc_[0]; c < nc_[1]; c++) {
    rootChild_[ns_[c]] = int(c);
    for (uint32_t e = ne_[c]; e < ne_[c + 1]; e++) {
      int w = entryWord(e);
      if (wordLen(w) == 1) { char16_t ch = pool_[wo_[w]]; charId_[ch] = w; read_[ch].push_back({ns_[c], entryCost(e)}); }
    }
  }
  for (uint32_t w = 0; w < h_->nWords && w < 5000; w++)     // 標點等單字元詞
    if (wordLen(int(w)) == 1) charId_.emplace(char16_t(pool_[wo_[w]]), int(w));
  wordIdx_.reserve(h_->nWords * 5 / 4);
  for (uint32_t w = 0; w < h_->nWords; w++) wordIdx_.emplace(word(int(w)), int(w));
  return true;
}

int Model::findWord(const std::u16string& s) const { auto it = wordIdx_.find(s); return it == wordIdx_.end() ? -1 : it->second; }

float Model::pair(int w, int x) const {
  if (!pairWord(w) || !pairWord(x) || w == x) return 0;
  uint32_t lo = ps_[w], hi = ps_[w + 1]; const uint32_t end = hi, key = uint32_t(x) << 14;
  while (lo < hi) { uint32_t m = (lo + hi) >> 1; if (pk_[m] < key) lo = m + 1; else hi = m; }
  if (lo < end && (pk_[lo] >> 14) == uint32_t(x)) return float(pk_[lo] & 16383) / 16.f - 4.f;
  const float ex = std::exp(float(int(pm_[w]) + int(pm_[x]) - 2) / 512.f) / pTot_; return std::log(1.7f / (ex + 1.5f));
}

int Model::findBi(int a, int b) const {
  if (a < 0 || a >= nWords()) return -1;
  uint32_t lo = bst_[a], hi = bst_[a + 1];
  const uint32_t key = uint32_t(b) << 14;
  while (lo < hi) { uint32_t m = (lo + hi) >> 1; if (bk_[m] < key) lo = m + 1; else hi = m; }
  return lo < bst_[a + 1] && (bk_[lo] >> 14) == uint32_t(b) ? int(lo) : -1;
}

float Model::score(const LmState& s, int w, LmState* ns) const {
  int bj = findBi(s.w1, w);
  if (ns) { ns->w1 = w; ns->bi = bj; }
  float acc = 0;
  if (s.bi >= 0) {
    uint32_t lo = tst_[s.bi], hi = tst_[s.bi + 1], e = hi;
    const uint32_t key = uint32_t(w) << 14;
    while (lo < hi) { uint32_t m = (lo + hi) >> 1; if (tk_[m] < key) lo = m + 1; else hi = m; }
    if (lo < e && (tk_[lo] >> 14) == uint32_t(w)) return -float(tk_[lo] & 16383) / LM_PSCALE;
    acc = biBow(s.bi);
  }
  if (bj >= 0) return acc - float(bk_[bj] & 16383) / LM_PSCALE;
  return acc + ((s.w1 >= 0 && s.w1 < nWords()) ? ub_[s.w1] : 0.f) + up_[w];
}
}  // namespace ss
