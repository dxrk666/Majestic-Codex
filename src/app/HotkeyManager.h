#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>

namespace mcodex {

class HotkeyManager {
public:
    static constexpr int kToggleHotkeyId = 1;

    bool Register(HWND hwnd, uint32_t modifiers, uint32_t vk);
    void Unregister(HWND hwnd);

    bool IsRegistered() const { return registered_; }
    DWORD LastError() const { return lastError_; }
    uint32_t Modifiers() const { return modifiers_; }
    uint32_t Vk() const { return vk_; }

    static bool IsBindableVk(uint32_t vk);
    static std::string FormatHotkeyUtf8(uint32_t modifiers, uint32_t vk);
    static std::wstring FormatHotkeyWide(uint32_t modifiers, uint32_t vk);

private:
    bool registered_ = false;
    DWORD lastError_ = 0;
    uint32_t modifiers_ = 0;
    uint32_t vk_ = 0;
};

}  // namespace mcodex
