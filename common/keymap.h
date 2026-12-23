#pragma once
#include <windows.h>
// 以美式配置把虛擬鍵轉成字元（注音鍵盤位置以此為準，不受其他語言配置影響）
static inline WCHAR SsVkToChar(UINT vk, bool shift, bool caps, bool* numpad) {
  *numpad = false;
  if (vk >= 'A' && vk <= 'Z') return WCHAR((shift != caps) ? vk : vk + 32);
  if (vk >= '0' && vk <= '9') { static const char S[] = ")!@#$%^&*("; return shift ? WCHAR(S[vk - '0']) : WCHAR(vk); }
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { *numpad = true; return WCHAR('0' + vk - VK_NUMPAD0); }
  switch (vk) {
    case VK_MULTIPLY: *numpad = true; return '*'; case VK_ADD: *numpad = true; return '+'; case VK_SUBTRACT: *numpad = true; return '-'; case VK_DECIMAL: *numpad = true; return '.'; case VK_DIVIDE: *numpad = true; return '/';
    case VK_SPACE: return ' ';
    case VK_OEM_1: return shift ? ':' : ';'; case VK_OEM_PLUS: return shift ? '+' : '='; case VK_OEM_COMMA: return shift ? '<' : ','; case VK_OEM_MINUS: return shift ? '_' : '-'; case VK_OEM_PERIOD: return shift ? '>' : '.';
    case VK_OEM_2: return shift ? '?' : '/'; case VK_OEM_3: return shift ? '~' : '`'; case VK_OEM_4: return shift ? '{' : '['; case VK_OEM_5: return shift ? '|' : '\\'; case VK_OEM_6: return shift ? '}' : ']'; case VK_OEM_7: return shift ? '"' : '\'';
  }
  return 0;
}
