#pragma once

#include <Windows.h>
#include <shellapi.h>

#include <string>

namespace mcodex {

inline constexpr UINT kMsgTrayCallback = WM_APP + 10;

enum TrayCommand : UINT {
    kTrayCmdToggle = 1001,
    kTrayCmdTogglePin = 1002,
    kTrayCmdCheckUpdates = 1003,
    kTrayCmdResetPos = 1004,
    kTrayCmdExit = 1005,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Create(HWND ownerHwnd, HINSTANCE hInstance, const std::wstring& tooltip);
    void Destroy();
    void UpdateTooltip(const std::wstring& tooltip);
    void ShowContextMenu(const std::wstring& hotkeyLabel, bool overlayVisible, bool pinned);

    UINT TaskbarCreatedMessageId() const { return taskbarCreatedMsg_; }
    void ReaddAfterExplorerRestart();

private:
    HWND ownerHwnd_ = nullptr;
    HICON icon_ = nullptr;
    NOTIFYICONDATAW nid_ = {};
    bool added_ = false;
    UINT taskbarCreatedMsg_ = 0;
};

}  // namespace mcodex
