#include "render/MiniHudWindow.h"

#include <ShellScalingApi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mcodex {

namespace {

constexpr wchar_t kMiniHudClassName[] = L"MajesticCodex_MiniHud_WndClass";

float QueryMonitorDpiScale(HMONITOR monitor) {
    if (monitor != nullptr) {
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
            return std::clamp(static_cast<float>(dpiX) / 96.0f, 0.75f, 3.0f);
        }
    }
    return 1.0f;
}

std::wstring FormatCountdownWide(int totalSeconds) {
    const bool negative = totalSeconds < 0;
    const int absSec = negative ? -totalSeconds : totalSeconds;
    const int mins = absSec / 60;
    const int secs = absSec % 60;
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%s%02d:%02d", negative ? L"-" : L"", mins, secs);
    return buf;
}

D2D1_COLOR_F Rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

}  // namespace

MiniHudWindow::~MiniHudWindow() {
    Destroy();
}

LRESULT CALLBACK MiniHudWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool MiniHudWindow::Create(HINSTANCE hInstance) {
    Destroy();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &MiniHudWindow::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kMiniHudClassName;
    RegisterClassExW(&wc);

    // Strictly click-through, non-activating, topmost layered window
    const DWORD exStyle =
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;

    hwnd_ = CreateWindowExW(
        exStyle,
        kMiniHudClassName,
        L"Majestic Codex HUD",
        WS_POPUP,
        0,
        0,
        1,
        1,
        nullptr,
        nullptr,
        hInstance,
        nullptr);
    if (hwnd_ == nullptr) {
        return false;
    }

    return EnsureD2DResources();
}

void MiniHudWindow::Destroy() {
    visible_ = false;
    dcTarget_.Reset();
    dwriteFactory_.Reset();
    d2dFactory_.Reset();
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool MiniHudWindow::EnsureD2DResources() {
    if (!d2dFactory_) {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
            return false;
        }
    }
    if (!dcTarget_) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f,
            96.0f,
            D2D1_RENDER_TARGET_USAGE_NONE,
            D2D1_FEATURE_LEVEL_DEFAULT);
        if (FAILED(d2dFactory_->CreateDCRenderTarget(&props, dcTarget_.GetAddressOf()))) {
            return false;
        }
        // Grayscale antialiasing prevents color fringing on transparent layered windows
        dcTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    if (!dwriteFactory_) {
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
            return false;
        }
    }
    return true;
}

void MiniHudWindow::Hide() {
    if (hwnd_ != nullptr && visible_) {
        ShowWindow(hwnd_, SW_HIDE);
        visible_ = false;
    }
}

void MiniHudWindow::UpdateAndRender(
    const std::vector<HudTimerItem>& items,
    HudCorner corner,
    float backgroundOpacity,
    HMONITOR targetMonitor,
    bool shouldShow) {
    if (hwnd_ == nullptr) return;

    if (!shouldShow || items.empty()) {
        Hide();
        return;
    }

    if (!EnsureD2DResources()) return;

    if (targetMonitor == nullptr) {
        POINT zero = {0, 0};
        targetMonitor = MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    }

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(targetMonitor, &mi)) {
        return;
    }

    const float scale = QueryMonitorDpiScale(targetMonitor);
    const float alpha = std::clamp(backgroundOpacity + 0.04f, 0.90f, 0.99f);

    const int visibleCount = static_cast<int>(std::min<size_t>(items.size(), 6));
    const int padX = static_cast<int>(std::round(14.0f * scale));
    const int padY = static_cast<int>(std::round(10.0f * scale));
    const int headerH = static_cast<int>(std::round(20.0f * scale));
    const int rowH = static_cast<int>(std::round(24.0f * scale));
    const int width = static_cast<int>(std::round(246.0f * scale));
    const int height = padY * 2 + headerH + rowH * visibleCount + static_cast<int>(std::round(4.0f * scale));

    // Create 32-bit premultiplied BGRA DIB section for UpdateLayeredWindow
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;  // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp == nullptr) {
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return;
    }

    HGDIOBJ prevObj = SelectObject(memDc, bmp);
    RECT bindRect = {0, 0, width, height};

    if (SUCCEEDED(dcTarget_->BindDC(memDc, &bindRect))) {
        dcTarget_->BeginDraw();
        dcTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

        const bool anyUrgent = std::any_of(items.begin(), items.end(), [](const HudTimerItem& it) {
            return it.expired || (!it.paused && it.remainingSec < 30);
        });

        // Brushes (Obsidian Monochrome + Muted Amber for < 30s urgency)
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bgBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> borderBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> accentBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> headerBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> amberBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> mutedBrush;

        dcTarget_->CreateSolidColorBrush(Rgba(13, 15, 20, alpha), &bgBrush);
        dcTarget_->CreateSolidColorBrush(Rgba(255, 255, 255, 0.10f), &borderBrush);
        dcTarget_->CreateSolidColorBrush(anyUrgent ? Rgba(207, 160, 82, 1.0f) : Rgba(255, 255, 255, 0.24f), &accentBrush);
        dcTarget_->CreateSolidColorBrush(Rgba(141, 149, 165, 0.95f), &headerBrush);
        dcTarget_->CreateSolidColorBrush(Rgba(236, 238, 242, 1.0f), &textBrush);
        dcTarget_->CreateSolidColorBrush(Rgba(207, 160, 82, 1.0f), &amberBrush);
        dcTarget_->CreateSolidColorBrush(Rgba(141, 149, 165, 0.88f), &mutedBrush);

        const float radius = 10.0f * scale;
        const float halfStroke = 0.75f * scale;
        const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(
            D2D1::RectF(halfStroke, halfStroke, width - halfStroke, height - halfStroke),
            radius,
            radius);
        dcTarget_->FillRoundedRectangle(pill, bgBrush.Get());
        dcTarget_->DrawRoundedRectangle(pill, borderBrush.Get(), 1.25f * scale);

        // Left vertical accent stripe
        const float stripeW = 3.5f * scale;
        const float stripePad = 8.0f * scale;
        const D2D1_ROUNDED_RECT stripe = D2D1::RoundedRect(
            D2D1::RectF(4.0f * scale, stripePad, 4.0f * scale + stripeW, height - stripePad),
            stripeW * 0.5f,
            stripeW * 0.5f);
        dcTarget_->FillRoundedRectangle(stripe, accentBrush.Get());

        // DirectWrite text formats
        Microsoft::WRL::ComPtr<IDWriteTextFormat> headerFmt;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> labelFmt;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> timeFmt;

        dwriteFactory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 10.5f * scale, L"ru-RU", &headerFmt);
        dwriteFactory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 13.0f * scale, L"ru-RU", &labelFmt);
        dwriteFactory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 13.5f * scale, L"ru-RU", &timeFmt);

        if (labelFmt) {
            labelFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            labelFmt->SetTrimming(&trim, nullptr);
        }
        if (timeFmt) {
            timeFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            timeFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        const float textLeft = static_cast<float>(padX) + 2.0f * scale;
        const float textRight = static_cast<float>(width - padX);
        const float timeColW = 66.0f * scale;

        // Compact header
        if (headerFmt) {
            const std::wstring hdr = L"MAJESTIC CODEX • ТАЙМЕРЫ ПК";
            const D2D1_RECT_F hdrRect = D2D1::RectF(
                textLeft,
                static_cast<float>(padY) - 2.0f * scale,
                textRight,
                static_cast<float>(padY + headerH));
            dcTarget_->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), headerFmt.Get(), hdrRect, headerBrush.Get());
        }

        // Rows
        for (int i = 0; i < visibleCount; ++i) {
            const auto& item = items[static_cast<size_t>(i)];
            const float y0 = static_cast<float>(padY + headerH + i * rowH + 2.0f * scale);
            const float y1 = y0 + static_cast<float>(rowH);

            if (labelFmt) {
                const D2D1_RECT_F lblRect = D2D1::RectF(textLeft, y0, textRight - timeColW, y1);
                dcTarget_->DrawTextW(
                    item.label.c_str(),
                    static_cast<UINT32>(item.label.size()),
                    labelFmt.Get(),
                    lblRect,
                    item.paused ? mutedBrush.Get() : textBrush.Get());
            }

            if (timeFmt) {
                const std::wstring timeStr = item.expired
                                                 ? L"ГОТОВО"
                                                 : (item.paused ? (L"|| " + FormatCountdownWide(item.remainingSec))
                                                                : FormatCountdownWide(item.remainingSec));
                ID2D1SolidColorBrush* valBrush = textBrush.Get();
                if (item.expired || (!item.paused && item.remainingSec < 30)) {
                    valBrush = amberBrush.Get();
                } else if (item.paused) {
                    valBrush = mutedBrush.Get();
                }
                const D2D1_RECT_F valRect = D2D1::RectF(textRight - timeColW, y0, textRight, y1);
                dcTarget_->DrawTextW(
                    timeStr.c_str(),
                    static_cast<UINT32>(timeStr.size()),
                    timeFmt.Get(),
                    valRect,
                    valBrush);
            }
        }

        dcTarget_->EndDraw();
    }

    // Position in configured corner of monitor work area
    const int margin = static_cast<int>(std::round(18.0f * scale));
    POINT ptDst = {};
    switch (corner) {
        case HudCorner::TopLeft:
            ptDst.x = mi.rcWork.left + margin;
            ptDst.y = mi.rcWork.top + margin;
            break;
        case HudCorner::BottomRight:
            ptDst.x = mi.rcWork.right - width - margin;
            ptDst.y = mi.rcWork.bottom - height - margin;
            break;
        case HudCorner::BottomLeft:
            ptDst.x = mi.rcWork.left + margin;
            ptDst.y = mi.rcWork.bottom - height - margin;
            break;
        case HudCorner::TopRight:
        default:
            ptDst.x = mi.rcWork.right - width - margin;
            ptDst.y = mi.rcWork.top + margin;
            break;
    }

    SIZE wndSize = {width, height};
    POINT ptSrc = {0, 0};
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(hwnd_, screenDc, &ptDst, &wndSize, memDc, &ptSrc, 0, &blend, ULW_ALPHA);

    SelectObject(memDc, prevObj);
    DeleteObject(bmp);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);

    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
    SetWindowPos(
        hwnd_,
        HWND_TOPMOST,
        ptDst.x,
        ptDst.y,
        width,
        height,
        SWP_NOACTIVATE | SWP_NOSENDCHANGING);
}

}  // namespace mcodex
