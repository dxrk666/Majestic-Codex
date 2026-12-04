#pragma once

#include "app/AppConfig.h"

#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include <vector>

namespace mcodex {

struct HudTimerItem {
    std::wstring label;
    int remainingSec = 0;
    bool paused = false;
    bool expired = false;
};

class MiniHudWindow {
public:
    MiniHudWindow() = default;
    ~MiniHudWindow();

    MiniHudWindow(const MiniHudWindow&) = delete;
    MiniHudWindow& operator=(const MiniHudWindow&) = delete;

    bool Create(HINSTANCE hInstance);
    void Destroy();

    void UpdateAndRender(
        const std::vector<HudTimerItem>& items,
        HudCorner corner,
        float backgroundOpacity,
        HMONITOR targetMonitor,
        bool shouldShow);

    void Hide();

    HWND Hwnd() const { return hwnd_; }
    bool IsVisible() const { return visible_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    bool EnsureD2DResources();

    HWND hwnd_ = nullptr;
    bool visible_ = false;
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> dcTarget_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
};

}  // namespace mcodex
