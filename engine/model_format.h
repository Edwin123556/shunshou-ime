#pragma once
#include <cstdint>
// 模型檔版面：檔頭 + 多個區段，全部小端序、8 位元組對齊，可直接記憶體映射。
#define MODEL_MAGIC "SSZYLM02"
#define LM_PSCALE 512.0f   // logP 量化：0..-32，步進 1/512
enum { SEC_WOFF, SEC_POOL, SEC_UPROB, SEC_UBOW, SEC_BSTART, SEC_BKEY, SEC_BBOW, SEC_TSTART, SEC_TKEY,
       SEC_SYL, SEC_NSYL, SEC_NCHILD, SEC_NENTRY, SEC_ENTRY,
       SEC_PMASS, SEC_PSTART, SEC_PKEY, SEC_COUNT = 20 };
struct ModelHeader {
  char magic[8];
  uint32_t nWords, nSeen, nBi, nTri, nSyl, nNodes, nEntries, nPool;
  uint64_t fileSize;
  uint64_t off[SEC_COUNT], len[SEC_COUNT];
};
enum { W_UNK = 0, W_BOS = 1, W_EOS = 2, W_ENG = 3, W_NUM = 4 };
