#pragma once

#include <Windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

struct ImFont;

namespace mcodex {

class DCompRenderer {
public:
    DCompRenderer() = default;
    ~DCompRenderer();

    DCompRenderer(const DCompRenderer&) = delete;
    DCompRenderer& operator=(const DCompRenderer&) = delete;

    bool Initialize(HWND hwnd, uint32_t width, uint32_t height, float dpiScale);
    void Shutdown();

    bool Resize(uint32_t width, uint32_t height);
    bool RebuildFontsForDpi(float dpiScale);

    void BeginFrame();
    void EndFrameAndPresent();

    bool IsInitialized() const { return initialized_; }
    float CurrentDpiScale() const { return dpiScale_; }
    const std::string& ActiveFontName() const { return activeFontName_; }

    ImFont* RegularFont() const { return regularFont_; }
    ImFont* TitleFont() const { return titleFont_; }
    ImFont* TimerFont() const { return timerFont_; }
    ID3D11ShaderResourceView* LogoTextureSrv() const { return logoSrv_.Get(); }

private:
    bool CreateRenderTarget();
    void ReleaseRenderTarget();
    void LoadEmbeddedLogoTexture();

    HWND hwnd_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    float dpiScale_ = 1.0f;
    bool initialized_ = false;
    bool imguiInitialized_ = false;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv_;
    Microsoft::WRL::ComPtr<IDCompositionDevice> dcompDevice_;
    Microsoft::WRL::ComPtr<IDCompositionTarget> dcompTarget_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> dcompVisual_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> logoTexture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> logoSrv_;

    ImFont* regularFont_ = nullptr;
    ImFont* titleFont_ = nullptr;
    ImFont* timerFont_ = nullptr;
    std::string activeFontName_ = "Default";
};

}  // namespace mcodex
