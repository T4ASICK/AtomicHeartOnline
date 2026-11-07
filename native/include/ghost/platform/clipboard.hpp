#pragma once
#include "ghost/engine/windows.hpp"
#include <cstring>
#include <string>

namespace ghost::platform
{
inline bool copy_clipboard(const std::wstring& value)
{
    const auto window=GetForegroundWindow();
    DWORD process{};
    GetWindowThreadProcessId(window,&process);
    if (process!=GetCurrentProcessId()) return false;
    const auto bytes=(value.size()+1)*sizeof(wchar_t);
    const auto memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if (!memory) return false;
    auto* data=GlobalLock(memory);
    if (!data) { GlobalFree(memory); return false; }
    std::memcpy(data,value.c_str(),bytes); GlobalUnlock(memory);
    if (!OpenClipboard(window)) { GlobalFree(memory); return false; }
    const bool copied=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory)!=nullptr;
    CloseClipboard();
    if (!copied) GlobalFree(memory); // Clipboard owns the allocation after success.
    return copied;
}
} // namespace ghost::platform
