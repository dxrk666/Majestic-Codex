#pragma once

#include "app/AppConfig.h"
#include "app/HotkeyManager.h"
#include "app/SingleInstance.h"
#include "app/TrayIcon.h"
#include "core/Calculator.h"
#include "core/DatabaseUpdater.h"
#include "core/LawDatabase.h"
#include "core/SearchEngine.h"
#include "core/TimerManager.h"
#include "render/DCompRenderer.h"
#include "render/MiniHudWindow.h"
#include "ui/CodexUi.h"

#include <Windows.h>

#include <cstdint>
#include <string>

namespace mcodex {

class OverlayApp {
public:
    OverlayApp(HINSTANCE hInstance, UINT activateExistingMsg, bool startMinimized);
    ~OverlayApp();

    OverlayApp(const OverlayApp&) = delete;
    OverlayApp& operator=(const OverlayApp&) = delete;

    bool Initialize();
    int RunMessageLoop();

private:
    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ShowOverlay(bool recordCurrentForeground);
    void HideOverlay(bool restorePreviousFocus);
    void SetPinnedClickThrough(bool enabled);
    void ToggleOverlayFromHotkey();
    void ResetWindowPosition();
    void SaveCurrentWindowBounds();
    void SyncMiniHud();
    void TickTimers();
    void RequestRender(int settleFrames = 2);
    void RenderFrame();
    void RebuildDatabaseViews();
    void ApplyUiActions(const UiActions& actions);
    void UpdateTimerTickSchedule();
    void ShowToast(const std::string& text, UINT durationMs = 1550);
    bool CopyUtf8ToClipboard(const std::string& utf8) const;
    void OpenHttpsUrl(const std::string& url) const;
    float CurrentDpiScale() const;

    HINSTANCE hInstance_ = nullptr;
    UINT activateExistingMsg_ = 0;
    bool startMinimized_ = false;

    StoragePaths paths_;
    AppConfig config_;

    HWND hwnd_ = nullptr;
    HWND prevForegroundHwnd_ = nullptr;
    bool visible_ = false;
    bool pinnedClickThrough_ = false;
    bool hidingProgrammatically_ = false;
    bool showingProgrammatically_ = false;
    bool listeningForHotkey_ = false;
    bool needsRender_ = false;
    int settleFramesRemaining_ = 0;
    uint32_t currentDpi_ = 96;
    bool timerTickActive_ = false;
    bool toastTimerActive_ = false;
    std::string toastMessage_;

    HotkeyManager hotkey_;
    TrayIcon tray_;
    DCompRenderer renderer_;
    MiniHudWindow miniHud_;

    LawDatabase db_;
    std::string dbSourceLabel_;
    SearchEngine searchEngine_;
    DetentionCalculator calculator_;
    TimerManager timerManager_;
    DatabaseUpdater updater_;
    CodexUi ui_;
};

}  // namespace mcodex
