#include "app/OverlayApp.h"

#include "resource_ids.h"
#include "ui/Theme.h"

#include <shellapi.h>

#include <imgui.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <cmath>
#include <cstring>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace mcodex {

namespace {

constexpr UINT kMsgRenderPulse = WM_APP + 20;
constexpr UINT kMsgDbUpdateFinished = WM_APP + 21;
constexpr UINT_PTR kTimerIdSecondTick = 101;
constexpr UINT_PTR kTimerIdToastClear = 102;

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

bool IsRectVisibleOnAnyMonitor(const RECT& r) {
    HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
    if (mon == nullptr) return false;
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;
    RECT intersect = {};
    if (!IntersectRect(&intersect, &r, &mi.rcWork)) return false;
    return (intersect.right - intersect.left) >= 120 && (intersect.bottom - intersect.top) >= 80;
}

}  // namespace

OverlayApp::OverlayApp(HINSTANCE hInstance, UINT activateExistingMsg, bool startMinimized)
    : hInstance_(hInstance),
      activateExistingMsg_(activateExistingMsg),
      startMinimized_(startMinimized) {}

OverlayApp::~OverlayApp() {
    if (hwnd_ != nullptr) {
        if (timerTickActive_) {
            KillTimer(hwnd_, kTimerIdSecondTick);
            timerTickActive_ = false;
        }
        if (toastTimerActive_) {
            KillTimer(hwnd_, kTimerIdToastClear);
            toastTimerActive_ = false;
        }
        hotkey_.Unregister(hwnd_);
    }
    tray_.Destroy();
    miniHud_.Destroy();
    renderer_.Shutdown();
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

float OverlayApp::CurrentDpiScale() const {
    return std::clamp(static_cast<float>(currentDpi_) / 96.0f, 0.75f, 3.0f);
}

void OverlayApp::RebuildDatabaseViews() {
    searchEngine_.BuildIndex(db_);
    ui_.OnDatabaseReloaded(db_, searchEngine_);
}

bool OverlayApp::Initialize() {
    paths_ = ResolveStoragePaths();
    config_ = LoadAppConfig(paths_);
    if (LoadBestLocalDatabase(paths_.cacheDir, config_.serverId, db_, &dbSourceLabel_)) {
        RebuildDatabaseViews();
    }

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &OverlayApp::WndProcStatic;
    wc.hInstance = hInstance_;
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMainWindowClassName;
    if (!RegisterClassExW(&wc)) {
        return false;
    }

    POINT cursorPt = {};
    GetCursorPos(&cursorPt);
    HMONITOR initMon = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(initMon, &mi);

    // Borderless DirectComposition overlay window (WS_EX_NOREDIRECTIONBITMAP for per-pixel alpha)
    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP;
    hwnd_ = CreateWindowExW(
        exStyle,
        kMainWindowClassName,
        L"Majestic Codex",
        WS_POPUP,
        mi.rcWork.left + 80,
        mi.rcWork.top + 80,
        config_.windowWidth,
        config_.windowHeight,
        nullptr,
        nullptr,
        hInstance_,
        this);
    if (hwnd_ == nullptr) {
        return false;
    }

    currentDpi_ = GetDpiForWindow(hwnd_);
    if (currentDpi_ == 0) currentDpi_ = 96;
    const float scale = CurrentDpiScale();

    const int physW = static_cast<int>(std::round(config_.windowWidth * scale));
    const int physH = static_cast<int>(std::round(config_.windowHeight * scale));
    int posX = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - physW) / 2;
    int posY = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - physH) / 2;

    if (config_.hasSavedPosition) {
        RECT savedRect = {config_.windowX, config_.windowY, config_.windowX + physW, config_.windowY + physH};
        if (IsRectVisibleOnAnyMonitor(savedRect)) {
            posX = config_.windowX;
            posY = config_.windowY;
        }
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, posX, posY, physW, physH, SWP_NOACTIVATE);

    if (!renderer_.Initialize(hwnd_, static_cast<uint32_t>(physW), static_cast<uint32_t>(physH), scale)) {
        return false;
    }
    Theme::Apply(scale, config_.backgroundOpacity);

    miniHud_.Create(hInstance_);

    hotkey_.Register(hwnd_, config_.hotkeyModifiers, config_.hotkeyVk);
    const std::wstring tip =
        L"Majestic Codex (" + HotkeyManager::FormatHotkeyWide(config_.hotkeyModifiers, config_.hotkeyVk) + L")";
    tray_.Create(hwnd_, hInstance_, tip);

    // Non-blocking background update check on startup (opening overlay never waits for network)
    updater_.StartAsyncCheck(paths_.cacheDir, config_.serverId, MCODEX_VERSION_STR, hwnd_, kMsgDbUpdateFinished);

    if (!startMinimized_) {
        ShowOverlay(/*recordCurrentForeground=*/false);
    }

    return true;
}

void OverlayApp::ShowOverlay(bool recordCurrentForeground) {
    if (hwnd_ == nullptr) return;

    if (recordCurrentForeground) {
        HWND fg = GetForegroundWindow();
        if (fg != nullptr && fg != hwnd_ && fg != miniHud_.Hwnd()) {
            prevForegroundHwnd_ = fg;
        } else {
            prevForegroundHwnd_ = nullptr;
        }
    } else if (!visible_) {
        prevForegroundHwnd_ = nullptr;
    }

    miniHud_.Hide();
    SetPinnedClickThrough(false);

    showingProgrammatically_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    visible_ = true;
    showingProgrammatically_ = false;

    ui_.OnOverlayShown();
    RequestRender(3);
}

void OverlayApp::SetPinnedClickThrough(bool enabled) {
    if (hwnd_ == nullptr || pinnedClickThrough_ == enabled) return;
    pinnedClickThrough_ = enabled;

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if (enabled) {
        exStyle |= (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    } else {
        exStyle &= ~(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    }
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    SetWindowPos(
        hwnd_,
        HWND_TOPMOST,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);

    if (visible_) {
        RequestRender(1);
    }
}

void OverlayApp::HideOverlay(bool restorePreviousFocus) {
    if (hwnd_ == nullptr) return;

    listeningForHotkey_ = false;
    SetPinnedClickThrough(false);
    const HWND targetRestore = restorePreviousFocus ? prevForegroundHwnd_ : nullptr;
    prevForegroundHwnd_ = nullptr;

    if (visible_) {
        hidingProgrammatically_ = true;
        ShowWindow(hwnd_, SW_HIDE);
        visible_ = false;
        hidingProgrammatically_ = false;
    }

    if (targetRestore != nullptr && IsWindow(targetRestore) && IsWindowVisible(targetRestore)) {
        SetForegroundWindow(targetRestore);
    }

    SyncMiniHud();
}

void OverlayApp::ToggleOverlayFromHotkey() {
    if (visible_) {
        if (config_.pinned && pinnedClickThrough_) {
            ShowOverlay(/*recordCurrentForeground=*/true);
        } else {
            const bool overlayHadFocus = (GetForegroundWindow() == hwnd_);
            HideOverlay(/*restorePreviousFocus=*/overlayHadFocus);
        }
    } else {
        ShowOverlay(/*recordCurrentForeground=*/true);
    }
}

void OverlayApp::ResetWindowPosition() {
    POINT pt = {};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;

    config_.windowWidth = 980;
    config_.windowHeight = 650;
    const float scale = CurrentDpiScale();
    const int physW = static_cast<int>(std::round(config_.windowWidth * scale));
    const int physH = static_cast<int>(std::round(config_.windowHeight * scale));
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - physW) / 2;
    const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - physH) / 2;

    config_.hasSavedPosition = true;
    config_.windowX = x;
    config_.windowY = y;
    SaveAppConfig(paths_, config_);

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, physW, physH, SWP_NOACTIVATE);
    RequestRender(2);
}

void OverlayApp::SaveCurrentWindowBounds() {
    if (hwnd_ == nullptr) return;
    RECT r = {};
    if (GetWindowRect(hwnd_, &r)) {
        const float scale = CurrentDpiScale();
        config_.hasSavedPosition = true;
        config_.windowX = r.left;
        config_.windowY = r.top;
        config_.windowWidth = std::clamp(static_cast<int>(std::round((r.right - r.left) / scale)), 760, 1800);
        config_.windowHeight = std::clamp(static_cast<int>(std::round((r.bottom - r.top) / scale)), 520, 1200);
        SaveAppConfig(paths_, config_);
    }
}

void OverlayApp::UpdateTimerTickSchedule() {
    const bool anyRunning = timerManager_.HasRunningTimers();
    if (anyRunning && !timerTickActive_) {
        SetTimer(hwnd_, kTimerIdSecondTick, 1000, nullptr);
        timerTickActive_ = true;
    } else if (!anyRunning && timerTickActive_) {
        KillTimer(hwnd_, kTimerIdSecondTick);
        timerTickActive_ = false;
    }
}

void OverlayApp::TickTimers() {
    const TimerTickResult res = timerManager_.TickNow();
    UpdateTimerTickSchedule();
    if (res.anyJustExpired && config_.timerSoundEnabled) {
        TimerManager::PlaySoftChime();
    }
    if (res.anyChanged) {
        if (visible_) {
            RequestRender(1);
        } else {
            SyncMiniHud();
        }
    }
}

void OverlayApp::SyncMiniHud() {
    if (visible_ || !timerManager_.HasAnyTimers()) {
        miniHud_.Hide();
        return;
    }

    std::vector<HudTimerItem> hudItems;
    hudItems.reserve(timerManager_.Timers().size());
    for (const auto& t : timerManager_.Timers()) {
        hudItems.push_back(HudTimerItem{
            Utf8ToWide(t.label),
            t.remainingSec,
            t.paused,
            t.expired,
        });
    }

    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY);
    miniHud_.UpdateAndRender(hudItems, config_.hudCorner, config_.backgroundOpacity, mon, /*shouldShow=*/true);
}

void OverlayApp::RequestRender(int settleFrames) {
    needsRender_ = true;
    settleFramesRemaining_ = std::max(settleFramesRemaining_, settleFrames);
    if (hwnd_ != nullptr && visible_) {
        PostMessageW(hwnd_, kMsgRenderPulse, 0, 0);
    }
}

void OverlayApp::ShowToast(const std::string& text, UINT durationMs) {
    toastMessage_ = text;
    if (hwnd_ != nullptr) {
        SetTimer(hwnd_, kTimerIdToastClear, durationMs, nullptr);
        toastTimerActive_ = true;
    }
    RequestRender(1);
}

bool OverlayApp::CopyUtf8ToClipboard(const std::string& utf8) const {
    if (utf8.empty()) return false;
    const std::wstring wide = Utf8ToWide(utf8);
    if (wide.empty()) return false;

    if (!OpenClipboard(hwnd_)) return false;
    EmptyClipboard();

    const size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem == nullptr) {
        CloseClipboard();
        return false;
    }

    if (void* dst = GlobalLock(mem); dst != nullptr) {
        std::memcpy(dst, wide.c_str(), bytes);
        GlobalUnlock(mem);
        if (SetClipboardData(CF_UNICODETEXT, mem) == nullptr) {
            GlobalFree(mem);
            CloseClipboard();
            return false;
        }
    } else {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }

    CloseClipboard();
    return true;
}

void OverlayApp::OpenHttpsUrl(const std::string& url) const {
    if (url.rfind("https://", 0) != 0) {
        return;
    }
    const std::wstring wideUrl = Utf8ToWide(url);
    if (!wideUrl.empty()) {
        ShellExecuteW(nullptr, L"open", wideUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void OverlayApp::ApplyUiActions(const UiActions& actions) {
    if (actions.startTitlebarDrag) {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        SaveCurrentWindowBounds();
    }

    if (actions.startCornerResize) {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTBOTTOMRIGHT, 0);
        SaveCurrentWindowBounds();
    }

    if (actions.requestTogglePin) {
        config_.pinned = !config_.pinned;
        if (!config_.pinned) {
            SetPinnedClickThrough(false);
        }
        SaveAppConfig(paths_, config_);
        RequestRender(2);
    }

    if (actions.requestBeginHotkeyListen) {
        listeningForHotkey_ = true;
        hotkey_.Unregister(hwnd_);
        RequestRender(2);
    }

    if (actions.requestCancelHotkeyListen) {
        listeningForHotkey_ = false;
        hotkey_.Register(hwnd_, config_.hotkeyModifiers, config_.hotkeyVk);
        RequestRender(2);
    }

    if (actions.configChanged) {
        Theme::Apply(CurrentDpiScale(), config_.backgroundOpacity);
        SaveAppConfig(paths_, config_);
        RequestRender(2);
    }

    if (actions.autostartToggled) {
        ApplyWindowsAutostart(config_.autostartEnabled);
        SaveAppConfig(paths_, config_);
        RequestRender(1);
    }

    if (actions.requestResetPosition) {
        ResetWindowPosition();
    }

    if (actions.requestCheckUpdates) {
        updater_.StartAsyncCheck(paths_.cacheDir, config_.serverId, MCODEX_VERSION_STR, hwnd_, kMsgDbUpdateFinished);
        RequestRender(1);
    }

    if (!actions.switchServerId.empty() && actions.switchServerId != config_.serverId) {
        config_.serverId = actions.switchServerId;
        SaveAppConfig(paths_, config_);
        if (LoadBestLocalDatabase(paths_.cacheDir, config_.serverId, db_, &dbSourceLabel_)) {
            RebuildDatabaseViews();
        }
        updater_.StartAsyncCheck(paths_.cacheDir, config_.serverId, MCODEX_VERSION_STR, hwnd_, kMsgDbUpdateFinished);
        RequestRender(2);
    }

    if (actions.timersChanged) {
        UpdateTimerTickSchedule();
        RequestRender(2);
    }

    if (!actions.copyToClipboard.empty()) {
        if (CopyUtf8ToClipboard(actions.copyToClipboard)) {
            ShowToast("Скопировано ✓");
        }
    }

    if (!actions.openUrl.empty()) {
        OpenHttpsUrl(actions.openUrl);
    }

    if (actions.requestHideRestoreFocus) {
        HideOverlay(/*restorePreviousFocus=*/true);
    }

    if (actions.requestExit) {
        PostQuitMessage(0);
    }
}

void OverlayApp::RenderFrame() {
    if (!visible_ || !renderer_.IsInitialized()) {
        needsRender_ = false;
        settleFramesRemaining_ = 0;
        return;
    }

    needsRender_ = false;

    UiContext ctx;
    ctx.dpiScale = CurrentDpiScale();
    ctx.dpi = currentDpi_;
    ctx.hotkeyLabel = HotkeyManager::FormatHotkeyUtf8(config_.hotkeyModifiers, config_.hotkeyVk);
    ctx.hotkeyRegistered = hotkey_.IsRegistered();
    ctx.hotkeyError = hotkey_.LastError();
    ctx.listeningForHotkey = listeningForHotkey_;
    ctx.pinnedClickThrough = pinnedClickThrough_;
    ctx.isPortable = paths_.isPortable;
    ctx.dbSourceLabel = dbSourceLabel_;
    ctx.updateStatus = updater_.GetStatus();
    ctx.toastMessage = toastMessage_;
    ctx.titleFont = renderer_.TitleFont();
    ctx.timerFont = renderer_.TimerFont();
    ctx.logoTexture = renderer_.LogoTextureSrv();

    renderer_.BeginFrame();
    const UiActions actions = ui_.Render(config_, ctx, db_, searchEngine_, calculator_, timerManager_);
    renderer_.EndFrameAndPresent();

    ApplyUiActions(actions);
}

LRESULT CALLBACK OverlayApp::WndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayApp* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayApp*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<OverlayApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayApp::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (activateExistingMsg_ != 0 && msg == activateExistingMsg_) {
        ShowOverlay(/*recordCurrentForeground=*/true);
        return 0;
    }
    if (tray_.TaskbarCreatedMessageId() != 0 && msg == tray_.TaskbarCreatedMessageId()) {
        tray_.ReaddAfterExplorerRestart();
        return 0;
    }

    // Interactive hotkey rebind mode (strictly inside focused overlay window)
    if (listeningForHotkey_ && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)) {
        const uint32_t vk = static_cast<uint32_t>(wParam);
        if (vk == VK_ESCAPE) {
            listeningForHotkey_ = false;
            hotkey_.Register(hwnd_, config_.hotkeyModifiers, config_.hotkeyVk);
            RequestRender(2);
            return 0;
        }
        if (HotkeyManager::IsBindableVk(vk)) {
            uint32_t mods = 0;
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= MOD_CONTROL;
            if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods |= MOD_ALT;
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods |= MOD_SHIFT;

            listeningForHotkey_ = false;
            config_.hotkeyModifiers = mods;
            config_.hotkeyVk = vk;
            hotkey_.Register(hwnd_, mods, vk);
            SaveAppConfig(paths_, config_);

            const std::wstring tip =
                L"Majestic Codex (" + HotkeyManager::FormatHotkeyWide(mods, vk) + L")";
            tray_.UpdateTooltip(tip);
            RequestRender(2);
            return 0;
        }
        return 0;
    }

    // Strict click-through while pinned and game is active
    if (pinnedClickThrough_) {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    }

    if (renderer_.IsInitialized()) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd_, msg, wParam, lParam)) {
            if (msg != WM_SETCURSOR && msg != WM_NCHITTEST) {
                RequestRender(2);
            }
            return 1;
        }
    }

    switch (msg) {
        case WM_PAINT:
            ValidateRect(hwnd_, nullptr);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            const float scale = CurrentDpiScale();
            mmi->ptMinTrackSize.x = static_cast<LONG>(std::round(760.0f * scale));
            mmi->ptMinTrackSize.y = static_cast<LONG>(std::round(520.0f * scale));
            return 0;
        }

        case WM_HOTKEY:
            if (static_cast<int>(wParam) == HotkeyManager::kToggleHotkeyId) {
                ToggleOverlayFromHotkey();
            }
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && visible_) {
                if (ui_.CloseActiveModalIfAny()) {
                    RequestRender(2);
                    return 0;
                }
                if (config_.pinned) {
                    SetPinnedClickThrough(true);
                    const HWND targetRestore = prevForegroundHwnd_;
                    if (targetRestore != nullptr && IsWindow(targetRestore) && IsWindowVisible(targetRestore)) {
                        SetForegroundWindow(targetRestore);
                    }
                } else {
                    HideOverlay(/*restorePreviousFocus=*/true);
                }
                return 0;
            }
            RequestRender(2);
            return 0;

        case WM_KEYUP:
        case WM_CHAR:
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_MOUSELEAVE:
            if (!pinnedClickThrough_) {
                RequestRender(2);
            }
            break;

        case WM_ACTIVATE: {
            const WORD state = LOWORD(wParam);
            if (state == WA_INACTIVE && visible_ && !hidingProgrammatically_ &&
                !showingProgrammatically_ && !listeningForHotkey_) {
                if (config_.pinned) {
                    SetPinnedClickThrough(true);
                } else {
                    HideOverlay(/*restorePreviousFocus=*/false);
                }
            } else if (state != WA_INACTIVE) {
                if (pinnedClickThrough_) {
                    SetPinnedClickThrough(false);
                }
                RequestRender(2);
            }
            return 0;
        }

        case WM_DPICHANGED: {
            currentDpi_ = HIWORD(wParam);
            if (currentDpi_ == 0) currentDpi_ = 96;
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested != nullptr) {
                SetWindowPos(
                    hwnd_,
                    HWND_TOPMOST,
                    suggested->left,
                    suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            const float scale = CurrentDpiScale();
            Theme::Apply(scale, config_.backgroundOpacity);
            renderer_.RebuildFontsForDpi(scale);
            RequestRender(3);
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED && renderer_.IsInitialized()) {
                const uint32_t w = LOWORD(lParam);
                const uint32_t h = HIWORD(lParam);
                if (w > 0 && h > 0) {
                    renderer_.Resize(w, h);
                    RequestRender(2);
                }
            }
            return 0;

        case WM_EXITSIZEMOVE:
            SaveCurrentWindowBounds();
            RequestRender(2);
            return 0;

        case WM_TIMER:
            if (wParam == kTimerIdSecondTick) {
                TickTimers();
            } else if (wParam == kTimerIdToastClear) {
                KillTimer(hwnd_, kTimerIdToastClear);
                toastTimerActive_ = false;
                toastMessage_.clear();
                RequestRender(1);
            }
            return 0;

        case kMsgTrayCallback:
            if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                ToggleOverlayFromHotkey();
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                tray_.ShowContextMenu(
                    HotkeyManager::FormatHotkeyWide(config_.hotkeyModifiers, config_.hotkeyVk),
                    visible_,
                    config_.pinned);
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case kTrayCmdToggle:
                    ToggleOverlayFromHotkey();
                    return 0;
                case kTrayCmdTogglePin:
                    config_.pinned = !config_.pinned;
                    if (!config_.pinned) {
                        SetPinnedClickThrough(false);
                    }
                    SaveAppConfig(paths_, config_);
                    RequestRender(2);
                    return 0;
                case kTrayCmdCheckUpdates:
                    updater_.StartAsyncCheck(
                        paths_.cacheDir, config_.serverId, MCODEX_VERSION_STR, hwnd_, kMsgDbUpdateFinished);
                    RequestRender(1);
                    return 0;
                case kTrayCmdResetPos:
                    ResetWindowPosition();
                    return 0;
                case kTrayCmdExit:
                    PostQuitMessage(0);
                    return 0;
                default:
                    break;
            }
            break;

        case kMsgRenderPulse:
            needsRender_ = true;
            return 0;

        case kMsgDbUpdateFinished:
            if (auto updated = updater_.TakeUpdatedDatabase(); updated.has_value()) {
                db_ = std::move(*updated);
                dbSourceLabel_ = "локальный кэш";
                RebuildDatabaseViews();
                ShowToast("База обновлена ✓", 2200);
            } else {
                RequestRender(1);
            }
            return 0;

        case WM_CLOSE:
            HideOverlay(/*restorePreviousFocus=*/true);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

int OverlayApp::RunMessageLoop() {
    MSG msg = {};
    // Strictly event-driven GetMessageW loop: 0% CPU and 0% GPU while hidden or idle
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);

        bool shouldQuit = false;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                shouldQuit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (shouldQuit) {
            break;
        }

        if (visible_ && needsRender_) {
            RenderFrame();
            if (settleFramesRemaining_ > 0) {
                settleFramesRemaining_ -= 1;
                if (settleFramesRemaining_ > 0 && visible_) {
                    PostMessageW(hwnd_, kMsgRenderPulse, 0, 0);
                }
            }
        }
    }

    return static_cast<int>(msg.wParam);
}

}  // namespace mcodex
