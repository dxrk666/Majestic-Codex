#include "render/DCompRenderer.h"

#include "resource_ids.h"
#include "ui/Theme.h"

#include <wincodec.h>

#include <imgui.h>
#include <imgui_freetype.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <filesystem>
#include <vector>

namespace mcodex {

namespace {

struct EmbeddedResourceView {
    const void* data = nullptr;
    size_t size = 0;
};

EmbeddedResourceView LoadRcData(int resourceId) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (res == nullptr) return {};
    HGLOBAL loaded = LoadResource(mod, res);
    if (loaded == nullptr) return {};
    const void* ptr = LockResource(loaded);
    const DWORD sz = SizeofResource(mod, res);
    if (ptr == nullptr || sz == 0) return {};
    return {ptr, static_cast<size_t>(sz)};
}

std::vector<ImWchar> BuildGlyphRanges() {
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(ImGui::GetIO().Fonts->GetGlyphRangesDefault());
    builder.AddRanges(ImGui::GetIO().Fonts->GetGlyphRangesCyrillic());

    // Full Unicode General Punctuation U+2010..U+2027 (hyphens, – —, ‘ ’ “ ” „, •, …)
    // plus legal symbols, currency, arrows, stars, and checkmarks.
    // Note: Latin-1 Supplement (« » §) is already included in GetGlyphRangesDefault() (0x0020..0x00FF).
    static constexpr ImWchar kExtraRanges[] = {
        0x2010, 0x2027,  // ‐ ‑ ‒ – — ― ‘ ’ ‚ ‛ “ ” „ ‟ • …
        0x20BD, 0x20BD,  // ₽
        0x2116, 0x2116,  // №
        0x2190, 0x21BA,  // ← ↑ → ↓ ↗ ↺
        0x2605, 0x2606,  // ★ ☆
        0x2713, 0x2715,  // ✓ ✔ ✕
        0,
    };
    builder.AddRanges(kExtraRanges);

    ImVector<ImWchar> built;
    builder.BuildRanges(&built);
    return std::vector<ImWchar>(built.begin(), built.end());
}

}  // namespace

DCompRenderer::~DCompRenderer() {
    Shutdown();
}

bool DCompRenderer::Initialize(HWND hwnd, uint32_t width, uint32_t height, float dpiScale) {
    Shutdown();
    hwnd_ = hwnd;
    width_ = std::max(1u, width);
    height_ = std::max(1u, height);
    dpiScale_ = std::clamp(dpiScale, 0.75f, 3.0f);

    // 1. Direct3D 11 device (BGRA support required for DirectComposition)
    const UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL achieved = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createFlags,
        levels,
        static_cast<UINT>(std::size(levels)),
        D3D11_SDK_VERSION,
        &device_,
        &achieved,
        &context_);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            createFlags,
            levels,
            static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION,
            &device_,
            &achieved,
            &context_);
        if (FAILED(hr)) {
            return false;
        }
    }

    // 2. DXGI factory & DirectComposition premultiplied-alpha swap chain
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    if (FAILED(device_.As(&dxgiDevice))) return false;

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgiDevice->GetAdapter(&adapter))) return false;

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 scDesc = {};
    scDesc.Width = width_;
    scDesc.Height = height_;
    scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.SampleDesc.Count = 1;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    hr = factory->CreateSwapChainForComposition(device_.Get(), &scDesc, nullptr, &swapChain_);
    if (FAILED(hr)) {
        return false;
    }

    if (!CreateRenderTarget()) {
        return false;
    }

    // 3. Bind swap chain to window via DirectComposition
    hr = DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&dcompDevice_));
    if (FAILED(hr)) return false;

    hr = dcompDevice_->CreateTargetForHwnd(hwnd_, TRUE, &dcompTarget_);
    if (FAILED(hr)) return false;

    hr = dcompDevice_->CreateVisual(&dcompVisual_);
    if (FAILED(hr)) return false;

    hr = dcompVisual_->SetContent(swapChain_.Get());
    if (FAILED(hr)) return false;

    hr = dcompTarget_->SetRoot(dcompVisual_.Get());
    if (FAILED(hr)) return false;

    hr = dcompDevice_->Commit();
    if (FAILED(hr)) return false;

    // 4. Dear ImGui initialization
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // Persisted cleanly in settings.json instead of imgui.ini
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    if (!ImGui_ImplWin32_Init(hwnd_)) return false;
    if (!ImGui_ImplDX11_Init(device_.Get(), context_.Get())) return false;
    imguiInitialized_ = true;

    Theme::Apply(dpiScale_, 0.94f);
    if (!RebuildFontsForDpi(dpiScale_)) {
        return false;
    }
    LoadEmbeddedLogoTexture();

    initialized_ = true;
    return true;
}

void DCompRenderer::LoadEmbeddedLogoTexture() {
    logoSrv_.Reset();
    logoTexture_.Reset();
    if (!device_ || !context_) return;

    const auto png = LoadRcData(IDR_APP_LOGO_PNG);
    if (png.data == nullptr || png.size == 0) return;

    Microsoft::WRL::ComPtr<IWICImagingFactory> wicFactory;
    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&wicFactory)))) {
        return;
    }

    Microsoft::WRL::ComPtr<IWICStream> stream;
    if (FAILED(wicFactory->CreateStream(&stream))) return;
    if (FAILED(stream->InitializeFromMemory(
            reinterpret_cast<WICInProcPointer>(const_cast<void*>(png.data)),
            static_cast<DWORD>(png.size)))) {
        return;
    }

    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wicFactory->CreateDecoderFromStream(
            stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) {
        return;
    }

    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return;

    UINT w = 0, h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > 1024 || h > 1024) return;

    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(wicFactory->CreateFormatConverter(&converter))) return;
    if (FAILED(converter->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return;
    }

    const UINT stride = w * 4;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * h);
    if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()))) {
        return;
    }

    // Create mipmapped RGBA texture once at startup so 128px downscales razor-sharp to 22-24px
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 0;  // Full mip chain
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    if (FAILED(device_->CreateTexture2D(&desc, nullptr, &logoTexture_))) {
        return;
    }

    context_->UpdateSubresource(logoTexture_.Get(), 0, nullptr, pixels.data(), stride, 0);

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MostDetailedMip = 0;
    srvDesc.Texture2D.MipLevels = static_cast<UINT>(-1);

    if (SUCCEEDED(device_->CreateShaderResourceView(logoTexture_.Get(), &srvDesc, &logoSrv_))) {
        context_->GenerateMips(logoSrv_.Get());
    } else {
        logoTexture_.Reset();
    }
}

void DCompRenderer::Shutdown() {
    initialized_ = false;
    logoSrv_.Reset();
    logoTexture_.Reset();
    if (imguiInitialized_) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        imguiInitialized_ = false;
    }

    regularFont_ = nullptr;
    titleFont_ = nullptr;
    timerFont_ = nullptr;

    dcompVisual_.Reset();
    dcompTarget_.Reset();
    dcompDevice_.Reset();
    ReleaseRenderTarget();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    hwnd_ = nullptr;
}

bool DCompRenderer::CreateRenderTarget() {
    ReleaseRenderTarget();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
        return false;
    }
    return SUCCEEDED(device_->CreateRenderTargetView(backBuffer.Get(), nullptr, &rtv_));
}

void DCompRenderer::ReleaseRenderTarget() {
    if (context_) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
    }
    rtv_.Reset();
}

bool DCompRenderer::Resize(uint32_t width, uint32_t height) {
    if (!initialized_ || !swapChain_) return false;
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width == width_ && height == height_) return true;

    width_ = width;
    height_ = height;
    ReleaseRenderTarget();
    const HRESULT hr = swapChain_->ResizeBuffers(0, width_, height_, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        return false;
    }
    if (!CreateRenderTarget()) {
        return false;
    }
    if (dcompDevice_) {
        dcompDevice_->Commit();
    }
    return true;
}

bool DCompRenderer::RebuildFontsForDpi(float dpiScale) {
    if (!imguiInitialized_) return false;
    dpiScale_ = std::clamp(dpiScale, 0.75f, 3.0f);

    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    io.Fonts->FontBuilderIO = ImGuiFreeType::GetBuilderForFreeType();
    io.Fonts->FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;

    // Keep glyph ranges static so ImGui atlas build can reference the pointer safely
    static std::vector<ImWchar> sGlyphRanges;
    sGlyphRanges = BuildGlyphRanges();

    static constexpr ImWchar kSymbolFallbackRanges[] = {
        0x2190, 0x21BA,  // ← ↑ → ↓ ↗ ↺
        0x25B6, 0x25CF,  // ▶ ▾ ●
        0x2605, 0x2606,  // ★ ☆
        0x2713, 0x2715,  // ✓ ✔ ✕
        0,
    };

    const auto embeddedInter = LoadRcData(IDR_FONT_INTER_REGULAR);
    const std::filesystem::path segoePath = L"C:\\Windows\\Fonts\\segoeui.ttf";
    const std::filesystem::path segoeSymPath = L"C:\\Windows\\Fonts\\seguisym.ttf";
    const bool hasSegoeSym = std::filesystem::exists(segoeSymPath);

    auto addSizedFont = [&](float basePx) -> ImFont* {
        const float px = std::round(basePx * dpiScale_);
        ImFont* font = nullptr;

        if (embeddedInter.data != nullptr) {
            ImFontConfig cfg;
            cfg.FontDataOwnedByAtlas = false;
            cfg.OversampleH = 1;
            cfg.OversampleV = 1;
            font = io.Fonts->AddFontFromMemoryTTF(
                const_cast<void*>(embeddedInter.data),
                static_cast<int>(embeddedInter.size),
                px,
                &cfg,
                sGlyphRanges.data());
            activeFontName_ = "Inter (embedded + FreeType)";
        } else if (std::filesystem::exists(segoePath)) {
            ImFontConfig cfg;
            cfg.OversampleH = 1;
            cfg.OversampleV = 1;
            font = io.Fonts->AddFontFromFileTTF(
                segoePath.string().c_str(),
                px,
                &cfg,
                sGlyphRanges.data());
            activeFontName_ = "Segoe UI (system + FreeType)";
        }

        if (font == nullptr) {
            font = io.Fonts->AddFontDefault();
            activeFontName_ = "ImGui Default";
            return font;
        }

        // Merge Segoe UI Symbol strictly for ★☆✓✕ so star badges never render as missing glyphs
        if (hasSegoeSym) {
            ImFontConfig symCfg;
            symCfg.MergeMode = true;
            symCfg.PixelSnapH = true;
            symCfg.OversampleH = 1;
            symCfg.OversampleV = 1;
            io.Fonts->AddFontFromFileTTF(
                segoeSymPath.string().c_str(),
                px,
                &symCfg,
                kSymbolFallbackRanges);
        }
        return font;
    };

    regularFont_ = addSizedFont(15.0f);
    titleFont_ = addSizedFont(18.0f);
    timerFont_ = addSizedFont(20.0f);
    io.FontDefault = regularFont_;

    ImGui_ImplDX11_InvalidateDeviceObjects();
    return ImGui_ImplDX11_CreateDeviceObjects();
}

void DCompRenderer::BeginFrame() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void DCompRenderer::EndFrameAndPresent() {
    ImGui::Render();

    constexpr float kClearTransparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11RenderTargetView* rtvRaw = rtv_.Get();
    context_->OMSetRenderTargets(1, &rtvRaw, nullptr);

    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(width_);
    vp.Height = static_cast<float>(height_);
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
    context_->ClearRenderTargetView(rtvRaw, kClearTransparent);

    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swapChain_->Present(0, 0);
}

}  // namespace mcodex
