#pragma once
// 輸入法 DLL 與背景程式之間的通訊格式（具名管道、訊息模式）
#include <windows.h>
#include <stdint.h>

#define SS_MAGIC 0x595A5353u   // 'SSZY'
#define SS_VER 1
#define SS_MAXTEXT 2048
#define SS_PIPE_FMT L"\\\\.\\pipe\\ShunShouIME.v1.%lu"

// {6E2B7C54-9C1D-4B7E-9A53-0C7F1E5A7D21}
static const CLSID CLSID_ShunShou = {0x6e2b7c54, 0x9c1d, 0x4b7e, {0x9a, 0x53, 0x0c, 0x7f, 0x1e, 0x5a, 0x7d, 0x21}};
// {B1F0A9C3-52E8-4D0B-8C4F-6A2D9E37C5B8}
static const GUID GUID_ShunShouProfile = {0xb1f0a9c3, 0x52e8, 0x4d0b, {0x8c, 0x4f, 0x6a, 0x2d, 0x9e, 0x37, 0xc5, 0xb8}};
#define SS_CLSID_STR L"{6E2B7C54-9C1D-4B7E-9A53-0C7F1E5A7D21}"
#define SS_PROFILE_STR L"{B1F0A9C3-52E8-4D0B-8C4F-6A2D9E37C5B8}"
#define SS_LANGID 0x0404
#define SS_NAME L"順手注音"

enum { SC_HELLO = 1, SC_TEST = 2, SC_KEY = 3, SC_TOGGLE = 4, SC_FOCUS = 5, SC_CARET = 6, SC_BEFORE = 7, SC_POLL = 8, SC_FLUSH = 9, SC_TERMINATED = 10, SC_HIDE = 11 };
enum { KF_SHIFT = 1, KF_CTRL = 2, KF_ALT = 4, KF_CAPS = 8, KF_NUMPAD = 16 };
enum { RF_EATEN = 1, RF_CHINESE = 2, RF_POLL = 4, RF_COMPOSING = 8, RF_CHANGED = 16, RF_PANEL = 32 };      // RF_PANEL：選字窗或符號表開著

#pragma pack(push, 4)
struct SsReq {
  uint32_t magic; uint16_t ver, cmd;
  uint32_t a, b, c;              // 鍵：a=vk b=字元 c=旗標；其他指令各自解讀
  int32_t rc[4];                 // SC_CARET：螢幕實體座標 左上右下
  uint32_t textLen;              // 後接 UTF-16
};
struct SsResp {
  uint32_t magic; uint16_t ver, flags;
  uint32_t seq; int32_t caret;
  uint32_t commitLen, preLen;    // 後接 commit、preedit（UTF-16）、attr（每字 1 位元組）
};
#pragma pack(pop)
#define SS_BUFSIZE (sizeof(SsResp) + SS_MAXTEXT * 5 + 64)
