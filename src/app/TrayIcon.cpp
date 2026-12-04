#include "app/TrayIcon.h"

#include "resource_ids.h"

#include <cwchar>

namespace mcodex {

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HWND ownerHwnd, HINSTANCE hInstance, const std::wstring& tooltip) {
    Destroy();
    ownerHwnd_ = ownerHwnd;
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    icon_ = static_cast<HICON>(LoadImageW(
        hInstance,
        MAKEINTRESOURCEW(IDI_APP_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (icon_ == nullptr) {
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }

    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = ownerHwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = kMsgTrayCallback;
    nid_.hIcon = icon_;
    wcsncpy_s(nid_.szTip, tooltip.c_str(), _TRUNCATE);

    added_ = (Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE);
    return added_;
}

void TrayIcon::Destroy() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    if (icon_ != nullptr) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
}

void TrayIcon::UpdateTooltip(const std::wstring& tooltip) {
    wcsncpy_s(nid_.szTip, tooltip.c_str(), _TRUNCATE);
    if (added_) {
        nid_.uFlags = NIF_TIP;
        Shell_NotifyIconW(NIM_MODIFY, &nid_);
    }
}

void TrayIcon::ReaddAfterExplorerRestart() {
    if (ownerHwnd_ == nullptr) return;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    added_ = (Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE);
}

void TrayIcon::ShowContextMenu(const std::wstring& hotkeyLabel, bool overlayVisible, bool pinned) {
    if (ownerHwnd_ == nullptr) return;

    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) return;

    const std::wstring toggleText =
        (overlayVisible ? L"Скрыть оверлей (" : L"Открыть оверлей (") + hotkeyLabel + L")";
    AppendMenuW(menu, MF_STRING, kTrayCmdToggle, toggleText.c_str());
    AppendMenuW(
        menu,
        MF_STRING | (pinned ? MF_CHECKED : MF_UNCHECKED),
        kTrayCmdTogglePin,
        L"Закрепить поверх игры (Pin)");
    AppendMenuW(menu, MF_STRING, kTrayCmdCheckUpdates, L"Проверить обновления базы");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayCmdResetPos, L"Сбросить позицию окна");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayCmdExit, L"Выход");

    SetMenuDefaultItem(menu, kTrayCmdToggle, FALSE);

    POINT pt = {};
    GetCursorPos(&pt);

    SetForegroundWindow(ownerHwnd_);
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(
        menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
        pt.x,
        pt.y,
        ownerHwnd_,
        nullptr));
    PostMessageW(ownerHwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd != 0) {
        PostMessageW(ownerHwnd_, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
    }
}

}  // namespace mcodex
