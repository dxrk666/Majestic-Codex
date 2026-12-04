#include "app/HotkeyManager.h"

namespace mcodex {

namespace {

std::wstring VkToDisplayName(uint32_t vk) {
    if (vk >= 'A' && vk <= 'Z') {
        return std::wstring(1, static_cast<wchar_t>(vk));
    }
    if (vk >= '0' && vk <= '9') {
        return std::wstring(1, static_cast<wchar_t>(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return L"F" + std::to_wstring(vk - VK_F1 + 1);
    }
    switch (vk) {
        case VK_SPACE: return L"Space";
        case VK_TAB: return L"Tab";
        case VK_INSERT: return L"Insert";
        case VK_DELETE: return L"Delete";
        case VK_HOME: return L"Home";
        case VK_END: return L"End";
        case VK_PRIOR: return L"PageUp";
        case VK_NEXT: return L"PageDown";
        case VK_OEM_3: return L"~";
        case VK_OEM_MINUS: return L"-";
        case VK_OEM_PLUS: return L"=";
        case VK_OEM_4: return L"[";
        case VK_OEM_6: return L"]";
        case VK_OEM_1: return L";";
        case VK_OEM_7: return L"'";
        case VK_OEM_COMMA: return L",";
        case VK_OEM_PERIOD: return L".";
        case VK_OEM_2: return L"/";
        default: break;
    }

    const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    if (sc != 0) {
        wchar_t name[64] = {};
        if (GetKeyNameTextW(static_cast<LONG>(sc << 16), name, 64) > 0) {
            return name;
        }
    }
    return L"Key " + std::to_wstring(vk);
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

}  // namespace

bool HotkeyManager::Register(HWND hwnd, uint32_t modifiers, uint32_t vk) {
    Unregister(hwnd);

    const uint32_t cleanMods = modifiers & (MOD_ALT | MOD_CONTROL | MOD_SHIFT);
    modifiers_ = cleanMods;
    vk_ = vk;

    if (hwnd == nullptr || !IsBindableVk(vk)) {
        lastError_ = ERROR_INVALID_PARAMETER;
        registered_ = false;
        return false;
    }

    // Pure Win32 RegisterHotKey: layout-independent VK for physical keys on RU/EN,
    // zero low-level input interception.
    if (RegisterHotKey(hwnd, kToggleHotkeyId, cleanMods | MOD_NOREPEAT, vk) != FALSE) {
        registered_ = true;
        lastError_ = 0;
        return true;
    }

    registered_ = false;
    lastError_ = GetLastError();
    return false;
}

void HotkeyManager::Unregister(HWND hwnd) {
    if (registered_ && hwnd != nullptr) {
        UnregisterHotKey(hwnd, kToggleHotkeyId);
    }
    registered_ = false;
}

bool HotkeyManager::IsBindableVk(uint32_t vk) {
    if (vk == 0 || vk == VK_ESCAPE || vk == VK_RETURN) return false;
    if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON) return false;
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) return false;
    if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return false;
    if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) return false;
    if (vk == VK_LWIN || vk == VK_RWIN) return false;
    return true;
}

std::wstring HotkeyManager::FormatHotkeyWide(uint32_t modifiers, uint32_t vk) {
    std::wstring out;
    if ((modifiers & MOD_CONTROL) != 0) out += L"Ctrl + ";
    if ((modifiers & MOD_ALT) != 0) out += L"Alt + ";
    if ((modifiers & MOD_SHIFT) != 0) out += L"Shift + ";
    out += VkToDisplayName(vk);
    return out;
}

std::string HotkeyManager::FormatHotkeyUtf8(uint32_t modifiers, uint32_t vk) {
    return WideToUtf8(FormatHotkeyWide(modifiers, vk));
}

}  // namespace mcodex
