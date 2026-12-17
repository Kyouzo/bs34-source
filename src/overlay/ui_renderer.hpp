
// ================================================================================
// Source archive verified by @imguisource_bot
// Channels:
// - ImGui Source (t.me/ImGui_Source_FIXNEY)
// - shit src 🧨 (t.me/il2cpp_src)
// ================================================================================

#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite.h>
#include <wincodec.h>
#include <objbase.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include <cmath>
#include "ui_state.hpp"

namespace melora {

using Microsoft::WRL::ComPtr;

// Set by the host to route D2D init diagnostics into its log. Receives a
// complete preformatted line; nullptr keeps diagnostics silent.
inline void (*DiagLog)(const char *) = nullptr;

inline void DiagStage(const char *stage, HRESULT hr)
{
    if (!DiagLog) return;
    char buf[192];
    sprintf_s(buf, "bsui: %s hr=%08lx", stage, static_cast<unsigned long>(hr));
    DiagLog(buf);
}

// IDXGIKeyedMutex::AcquireSync reports WAIT_TIMEOUT (0x102) and
// WAIT_ABANDONED (0x80) as positive values, so SUCCEEDED() treats a timeout
// as ownership. Only these two codes mean the key actually changed hands.
inline bool keyedAcquireHeld(HRESULT hr) { return hr == S_OK || hr == WAIT_ABANDONED; }

inline void DiagNote(const char *fmt, ...)
{
    if (!DiagLog) return;
    char buf[192];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    DiagLog(buf);
}

enum class Font : int {
    Sub12 = 0,      // 11.8px Regular (Russian subtitles, hints)
    Body14 = 1,     // 14.2px Regular (labels, dropdowns, tabs)
    Body14Med = 2,  // 14.2px Medium (values, active tabs, buttons)
    Head16Med = 3,  // 15.8px Medium (Aimbot, Triggerbot, Recoil control)
    Brand17 = 4,    // 16.6px Medium (melora brand)
    Avatar14 = 5,   // 13.8px SemiBold (V badge)
    Mono13 = 6,     // 13.0px Consolas (script editor)
    Count
};

enum class Align { Left, Center, Right };

// Direct3D 11 + Direct2D 1.1 DeviceContext renderer with REAL GPU Gaussian Blur Frosted Glass!
class Renderer {
public:
    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<ID3D11DeviceContext> d3dCtx;
    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<ID2D1Factory1> d2dFactory;
    ComPtr<ID2D1Device> d2dDevice;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<IDWriteFactory> dwriteFactory;
    ComPtr<IDWriteRenderingParams> textParams;

    // Live swapchain or offscreen capture target
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11Texture2D> offscreenTex;
    ComPtr<ID2D1Bitmap1> targetBmp;

    // Cross-device presentation: the private D3D11 device renders into this
    // keyed-mutex texture; the game device opens it and samples it.
    ComPtr<IDXGIKeyedMutex> sharedMutex;
    HANDLE sharedHnd = nullptr;

    // Offscreen backdrop buffer + real Direct2D 1.1 Gaussian Blur Effect!
    ComPtr<ID2D1Bitmap1> bgBmp;
    ComPtr<ID2D1Effect> blurEffect;
    UINT surfaceW = 0, surfaceH = 0;

    // Game back buffer mirror: the host copies the scene into this shared
    // texture, D2D blurs it as the glass input. Producer (game) keys 0 -> 1,
    // consumer (this device) keys 1 -> 0.
    ComPtr<ID3D11Texture2D> captureTex;
    ComPtr<IDXGIKeyedMutex> captureMutex;
    ComPtr<ID2D1Bitmap1> captureBmp;
    HANDLE captureHnd = nullptr;
    UINT captureW = 0, captureH = 0;
    bool blurSourceValid = false;

    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteTextFormat> fonts[(int)Font::Count];

    // A gradient brush is fully described by its colour pair plus the geometry
    // set at draw time, so cache a handful and reuse them. The menu open path
    // otherwise builds ~28 stop collections and brushes every frame.
    struct LinGradSlot
    {
        D2D1_COLOR_F c0{}, c1{};
        ComPtr<ID2D1LinearGradientBrush> brush;
    };
    struct RadGradSlot
    {
        D2D1_COLOR_F c0{}, c1{};
        ComPtr<ID2D1RadialGradientBrush> brush;
    };
    static constexpr int kGradSlots = 8;
    LinGradSlot linGrads[kGradSlots]{};
    RadGradSlot radGrads[kGradSlots]{};
    int linNext = 0;
    int radNext = 0;

    // Embedded raster assets (premultiplied BGRA). The source pointer doubles as
    // the cache key: one bitmap per distinct array.
    ComPtr<ID2D1Bitmap1> assetBmp;
    const uint8_t* assetSrc = nullptr;
    int clipDepth = 0;

    // Skin thumbnails: WebP on disk, decoded through WIC and kept as D2D
    // bitmaps keyed by file stem. A slot with `tried` set and no bitmap is a
    // confirmed miss and is never retried.
    struct IconSlot {
        ComPtr<ID2D1Bitmap1> bmp;
        int w = 0;
        int h = 0;
        bool tried = false;
        ULONGLONG nextTry = 0;
        ULONGLONG lastUse = 0;
    };
    std::unordered_map<std::string, IconSlot> iconCache;      // 128 px card thumbs
    std::unordered_map<std::string, IconSlot> iconCacheLarge; // 512 px preview art
    std::wstring iconDir;
    ComPtr<IWICImagingFactory> wicFactory;

    void setIconDir(const std::wstring& dir) {
        if (iconDir == dir) return;
        iconDir = dir;
        iconCache.clear();
        iconCacheLarge.clear();
    }

    // Direct2D needs a device created with D3D11_CREATE_DEVICE_BGRA_SUPPORT:
    // the engine's device has no such flag, so D2D1CreateDevice returns
    // E_INVALIDARG for it. Own a private device and share the result instead.
    bool initDevice() {
        if (!initFactories()) return false;

        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 4,
            D3D11_SDK_VERSION, &d3dDevice, nullptr, &d3dCtx);
        if (FAILED(hr)) {
            DiagStage("D3D11CreateDevice(HARDWARE)", hr);
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 4,
                D3D11_SDK_VERSION, &d3dDevice, nullptr, &d3dCtx);
            if (SUCCEEDED(hr))
                DiagNote("bsui: D3D11 device is WARP (software)");
        }
        if (FAILED(hr) || !d3dDevice || !d3dCtx) {
            DiagStage("D3D11CreateDevice(BGRA)", hr);
            return false;
        }

        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        if (SUCCEEDED(d3dDevice->QueryInterface(IID_PPV_ARGS(&dxgi))) &&
            SUCCEEDED(dxgi->GetAdapter(&adapter))) {
            DXGI_ADAPTER_DESC ad{};
            if (SUCCEEDED(adapter->GetDesc(&ad)))
                DiagNote("bsui: D2D device adapter vendor=%04x device=%04x vram=%lluMB",
                    static_cast<unsigned>(ad.VendorId), static_cast<unsigned>(ad.DeviceId),
                    static_cast<unsigned long long>(ad.DedicatedVideoMemory >> 20));
        }

        return initFromExisting(d3dDevice.Get(), d3dCtx.Get());
    }

    // Direct2D cannot attach to the host device (see initDevice), so this
    // renderer always owns its device. Kept private: attaching to a device
    // without BGRA support fails with E_INVALIDARG and there is no fallback.
private:
    bool initFactories() {
        if (!d2dFactory) {
            D2D1_FACTORY_OPTIONS opts = {};
            HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, &d2dFactory);
            if (FAILED(hr)) {
                DiagStage("D2D1CreateFactory", hr);
                return false;
            }
        }
        if (!dwriteFactory) {
            HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory.GetAddressOf()));
            if (FAILED(hr)) {
                DiagStage("DWriteCreateFactory", hr);
                return false;
            }
        }
        return true;
    }

    bool initFromExisting(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        (void)ctx;
        HRESULT hr = dev->QueryInterface(IID_PPV_ARGS(&dxgiDevice));
        if (FAILED(hr)) { DiagStage("QI IDXGIDevice", hr); return false; }
        hr = d2dFactory->CreateDevice(dxgiDevice.Get(), &d2dDevice);
        if (FAILED(hr)) { DiagStage("D2D CreateDevice", hr); return false; }
        hr = d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc);
        if (FAILED(hr)) { DiagStage("D2D CreateDeviceContext", hr); return false; }

        // A context created from a device inherits the desktop DPI (120 at 125 %
        // scaling), but every rect in this UI is authored in physical pixels.
        // Pin it to 96 so one DIP is one pixel and the layout lands as drawn.
        dc->SetDpi(96.f, 96.f);

        hr = dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush);
        if (FAILED(hr) || !brush) { DiagStage("D2D CreateSolidColorBrush", hr); return false; }
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        hr = dwriteFactory->CreateCustomRenderingParams(
            1.8f, 0.15f, 0.0f,
            DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
            &textParams);
        if (FAILED(hr) || !textParams) { DiagStage("DWrite CreateCustomRenderingParams", hr); return false; }
        dc->SetTextRenderingParams(textParams.Get());

        // Create real Direct2D 1.1 Gaussian Blur Effect for live frosted glass!
        hr = dc->CreateEffect(CLSID_D2D1GaussianBlur, &blurEffect);
        if (FAILED(hr) || !blurEffect) { DiagStage("D2D CreateEffect(GaussianBlur)", hr); return false; }

        // Pick modern smooth sans-serif font (Segoe UI Variable Text on Win11, fallback Segoe UI)
        const wchar_t* fam = L"Segoe UI";
        ComPtr<IDWriteFontCollection> sysCol;
        if (SUCCEEDED(dwriteFactory->GetSystemFontCollection(&sysCol))) {
            UINT32 idx = 0; BOOL exists = FALSE;
            if (SUCCEEDED(sysCol->FindFamilyName(L"Segoe UI Variable Text", &idx, &exists)) && exists) {
                fam = L"Segoe UI Variable Text";
            }
        }

        auto mk = [&](Font f, float sz, DWRITE_FONT_WEIGHT w) {
            HRESULT fhr = dwriteFactory->CreateTextFormat(fam, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                sz, L"en-us", &fonts[(int)f]);
            if (FAILED(fhr) || !fonts[(int)f]) {
                DiagNote("bsui: CreateTextFormat font=%d failed hr=%08lx",
                    static_cast<int>(f), static_cast<unsigned long>(fhr));
                return;
            }
            fonts[(int)f]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            fonts[(int)f]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        };
        mk(Font::Sub12,     11.6f, DWRITE_FONT_WEIGHT_NORMAL);
        mk(Font::Body14,    14.2f, DWRITE_FONT_WEIGHT_NORMAL);
        mk(Font::Body14Med, 14.2f, DWRITE_FONT_WEIGHT_MEDIUM);
        mk(Font::Head16Med, 15.8f, DWRITE_FONT_WEIGHT_MEDIUM);
        mk(Font::Brand17,   16.4f, DWRITE_FONT_WEIGHT_MEDIUM);
        mk(Font::Avatar14,  13.6f, DWRITE_FONT_WEIGHT_SEMI_BOLD);

        // Monospace for the script editor: exact caret math needs a fixed advance.
        HRESULT mhr = dwriteFactory->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"en-us", &fonts[(int)Font::Mono13]);
        if (FAILED(mhr) || !fonts[(int)Font::Mono13]) {
            DiagNote("bsui: CreateTextFormat Mono13 failed hr=%08lx", static_cast<unsigned long>(mhr));
        } else {
            fonts[(int)Font::Mono13]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            fonts[(int)Font::Mono13]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        return true;
    }

public:
    bool createBackdropBitmap(UINT w, UINT h) {
        bgBmp.Reset();
        surfaceW = std::max<UINT>(1, w);
        surfaceH = std::max<UINT>(1, h);
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.f, 96.f);
        if (!dc) return false;
        HRESULT hr = dc->CreateBitmap(D2D1::SizeU(surfaceW, surfaceH), nullptr, 0, bp, &bgBmp);
        if (FAILED(hr) || !bgBmp) {
            DiagNote("bsui: CreateBitmap(backdrop) %ux%u failed hr=%08lx", surfaceW, surfaceH,
                static_cast<unsigned long>(hr));
            return false;
        }
        return true;
    }

    bool createSwapChainForHwnd(HWND hwnd, UINT w, UINT h) {
        releaseTargets();
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory2;
        if (FAILED(dxgiDevice->GetAdapter(&adapter))) return false;
        if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory2)))) return false;

        DXGI_SWAP_CHAIN_DESC1 desc = {};
        desc.Width = std::max<UINT>(1, w);
        desc.Height = std::max<UINT>(1, h);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

        if (FAILED(factory2->CreateSwapChainForHwnd(d3dDevice.Get(), hwnd, &desc, nullptr, nullptr, &swapChain)))
            return false;
        return bindSwapChainTarget(desc.Width, desc.Height);
    }

    bool bindSwapChainTarget(UINT w, UINT h) {
        if (!swapChain) return false;
        dc->SetTarget(nullptr);
        targetBmp.Reset();
        ComPtr<IDXGISurface> backBuf;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuf)))) return false;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            96.f, 96.f);
        if (FAILED(dc->CreateBitmapFromDxgiSurface(backBuf.Get(), &bp, &targetBmp))) return false;
        return createBackdropBitmap(w, h);
    }

    bool resizeSwapChain(UINT w, UINT h) {
        if (!swapChain || w == 0 || h == 0) return false;
        dc->SetTarget(nullptr);
        targetBmp.Reset();
        bgBmp.Reset();
        if (FAILED(swapChain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) return false;
        return bindSwapChainTarget(w, h);
    }

    // Texture shared with the host device: D2D draws here, the host samples it.
    // Keyed mutex protocol: producer 0 -> 1, consumer 1 -> 0.
    bool createSharedTarget(UINT w, UINT h) {
        releaseSharedTarget();
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = std::max<UINT>(1, w);
        td.Height = std::max<UINT>(1, h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        HRESULT hr = d3dDevice->CreateTexture2D(&td, nullptr, &offscreenTex);
        if (FAILED(hr) || !offscreenTex) {
            DiagNote("bsui: CreateTexture2D(shared %ux%u) failed hr=%08lx", td.Width, td.Height,
                static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }
        hr = offscreenTex.As(&sharedMutex);
        if (FAILED(hr) || !sharedMutex) {
            DiagNote("bsui: QI shared keyed mutex failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }
        ComPtr<IDXGIResource> res;
        hr = offscreenTex.As(&res);
        if (FAILED(hr) || !res) {
            DiagNote("bsui: QI DXGIResource(shared) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }
        hr = res->GetSharedHandle(&sharedHnd);
        if (FAILED(hr) || !sharedHnd) {
            DiagNote("bsui: GetSharedHandle(shared) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }

        ComPtr<IDXGISurface> surf;
        hr = offscreenTex.As(&surf);
        if (FAILED(hr) || !surf) {
            DiagNote("bsui: QI IDXGISurface(shared) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.f, 96.f);
        hr = dc->CreateBitmapFromDxgiSurface(surf.Get(), &bp, &targetBmp);
        if (FAILED(hr) || !targetBmp) {
            DiagNote("bsui: CreateBitmapFromDxgiSurface(target) failed hr=%08lx",
                static_cast<unsigned long>(hr));
            releaseSharedTarget();
            return false;
        }
        if (!createBackdropBitmap(td.Width, td.Height)) {
            releaseSharedTarget();
            return false;
        }
        return true;
    }

    void releaseSharedTarget() {
        if (dc) dc->SetTarget(nullptr);
        targetBmp.Reset();
        bgBmp.Reset();
        sharedMutex.Reset();
        offscreenTex.Reset();
        sharedHnd = nullptr;
        surfaceW = surfaceH = 0;
    }

    // Waits are bounded: a missed frame beats a Present-thread deadlock.
    bool acquireShared() {
        if (!sharedMutex) return false;
        HRESULT hr = sharedMutex->AcquireSync(0, 16);
        if (!keyedAcquireHeld(hr)) {
            DiagNote("bsui: shared AcquireSync(0) hr=%08lx", static_cast<unsigned long>(hr));
            return false;
        }
        if (hr == WAIT_ABANDONED) DiagNote("bsui: shared mutex abandoned, recovered");
        return true;
    }
    void releaseShared() {
        if (!sharedMutex) return;
        if (d3dCtx) d3dCtx->Flush();
        HRESULT hr = sharedMutex->ReleaseSync(1);
        if (FAILED(hr)) DiagNote("bsui: shared ReleaseSync(1) hr=%08lx", static_cast<unsigned long>(hr));
    }

    // Shared mirror of the game's back buffer, created here and sampled by D2D.
    // The format follows the swap chain so the host can CopyResource into it.
    bool createCaptureSource(DXGI_FORMAT fmt, UINT w, UINT h) {
        releaseCaptureSource();
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = std::max<UINT>(1, w);
        td.Height = std::max<UINT>(1, h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = fmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        HRESULT hr = d3dDevice->CreateTexture2D(&td, nullptr, &captureTex);
        if (FAILED(hr) || !captureTex) {
            DiagNote("bsui: CreateTexture2D(capture fmt=%u %ux%u) failed hr=%08lx",
                static_cast<unsigned>(fmt), td.Width, td.Height, static_cast<unsigned long>(hr));
            releaseCaptureSource();
            return false;
        }
        hr = captureTex.As(&captureMutex);
        if (FAILED(hr) || !captureMutex) {
            DiagNote("bsui: QI capture keyed mutex failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseCaptureSource();
            return false;
        }
        ComPtr<IDXGIResource> res;
        hr = captureTex.As(&res);
        if (FAILED(hr) || !res) {
            DiagNote("bsui: QI DXGIResource(capture) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseCaptureSource();
            return false;
        }
        hr = res->GetSharedHandle(&captureHnd);
        if (FAILED(hr) || !captureHnd) {
            DiagNote("bsui: GetSharedHandle(capture) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseCaptureSource();
            return false;
        }

        ComPtr<IDXGISurface> surf;
        hr = captureTex.As(&surf);
        if (FAILED(hr) || !surf) {
            DiagNote("bsui: QI IDXGISurface(capture) failed hr=%08lx", static_cast<unsigned long>(hr));
            releaseCaptureSource();
            return false;
        }
        // Source-only bitmap: no CANNOT_DRAW flag, no render target bind needed.
        // IGNORE keeps the swap chain's alpha from darkening the blur; the
        // premultiplied mode is the measured fallback.
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(fmt, D2D1_ALPHA_MODE_IGNORE),
            96.f, 96.f);
        hr = dc->CreateBitmapFromDxgiSurface(surf.Get(), &bp, &captureBmp);
        if (FAILED(hr)) {
            bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
            hr = dc->CreateBitmapFromDxgiSurface(surf.Get(), &bp, &captureBmp);
        }
        if (FAILED(hr) || !captureBmp) {
            DiagStage("CreateBitmapFromDxgiSurface(capture)", hr);
            releaseCaptureSource();
            return false;
        }
        captureW = td.Width;
        captureH = td.Height;
        return true;
    }

    void releaseCaptureSource() {
        captureHeld = false;
        captureBmp.Reset();
        captureMutex.Reset();
        captureTex.Reset();
        captureHnd = nullptr;
        captureW = captureH = 0;
    }

    bool captureHeld = false;
    bool acquireCapture() {
        if (!captureMutex) return false;
        HRESULT hr = captureMutex->AcquireSync(1, 16);
        if (!keyedAcquireHeld(hr)) {
            DiagNote("bsui: capture AcquireSync(1) hr=%08lx", static_cast<unsigned long>(hr));
            captureHeld = false;
            return false;
        }
        if (hr == WAIT_ABANDONED) DiagNote("bsui: capture mutex abandoned, recovered");
        captureHeld = true;
        return true;
    }
    void releaseCapture() {
        if (!captureMutex || !captureHeld) return;
        captureHeld = false;
        if (d3dCtx) d3dCtx->Flush();
        HRESULT hr = captureMutex->ReleaseSync(0);
        if (FAILED(hr)) DiagNote("bsui: capture ReleaseSync(0) hr=%08lx", static_cast<unsigned long>(hr));
    }

    void releaseTargets() {
        releaseSharedTarget();
        releaseCaptureSource();
        swapChain.Reset();
    }

    void shutdown() {
        releaseTargets();
        blurEffect.Reset();
        assetBmp.Reset();
        assetSrc = nullptr;
        iconCache.clear();
        iconCacheLarge.clear();
        brush.Reset();
        for (auto &slot : linGrads)
            slot.brush.Reset();
        for (auto &slot : radGrads)
            slot.brush.Reset();
        linNext = 0;
        radNext = 0;
        textParams.Reset();
        for (int i = 0; i < (int)Font::Count; ++i) fonts[i].Reset();
        dc.Reset();
        d2dDevice.Reset();
        dxgiDevice.Reset();
        d3dCtx.Reset();
        d3dDevice.Reset();
        dwriteFactory.Reset();
        d2dFactory.Reset();
    }

    // Begin drawing the scene backdrop into bgBmp (so glass panels can blur it live!)
    void beginBackdrop(float uiScale) {
        dc->SetTarget(bgBmp.Get());
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Scale(uiScale, uiScale));
    }

    void endBackdrop() {
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->EndDraw();
    }

    // Begin main frame on the private shared target. It is a transparent layer,
    // not the game's back buffer, so it starts cleared every frame.
    void beginMain(float uiScale) {
        clipDepth = 0;
        dc->SetTarget(targetBmp.Get());
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        dc->SetTransform(D2D1::Matrix3x2F::Scale(uiScale, uiScale));
    }

    HRESULT endMain() {
        int popped = 0;
        while (clipDepth > 0) {
            dc->PopAxisAlignedClip();
            clipDepth--;
            popped++;
        }
        if (popped > 0)
            DiagNote("bsui: endMain popped %d leaked clip(s)", popped);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = dc->EndDraw();
        if (FAILED(hr))
            DiagNote("bsui: endMain EndDraw hr=%08lx", static_cast<unsigned long>(hr));
        return hr;
    }

    // Draws LIVE GPU-blurred frosted glass panel inside an exact rounded rectangle clip!
    void drawFrostedGlass(const Rect& r, float radius, float blurStdDev, float uiScale,
                          const Color& tintTop, const Color& tintBot,
                          const Color& rimTopLeft, const Color& rimBotRight, float alpha = 1.f) {
        if (!dc || alpha <= 0.01f) return;

        ComPtr<ID2D1RoundedRectangleGeometry> rrGeo;
        if (FAILED(d2dFactory->CreateRoundedRectangleGeometry(
            D2D1::RoundedRect(r.d2d(), radius, radius), &rrGeo))) return;

        // Soft ambient drop shadow behind the floating glass panel
        for (int i = 3; i >= 1; --i) {
            float exp = i * 6.5f;
            Rect sr = { r.x - exp * 0.5f, r.y + exp * 0.35f, r.w + exp, r.h + exp * 0.85f };
            fillRoundedRect(sr, radius + exp * 0.4f, Color::FromRGB(6, 4, 12, (uint8_t)(22 * alpha / i)));
        }

        // Push rounded geometry clip layer
        D2D1_LAYER_PARAMETERS1 lp = D2D1::LayerParameters1(
            r.d2d(), rrGeo.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            D2D1::IdentityMatrix(), alpha, nullptr, D2D1_LAYER_OPTIONS1_NONE);
        dc->PushLayer(lp, nullptr);

        // Blit real-time Gaussian-blurred game scene aligned 1:1 in physical pixels!
        if (blurEffect && captureBmp && blurSourceValid && blurStdDev > 0.5f) {
            // The capture follows the back buffer (a render-scale resolution),
            // so scale the image up to the target and keep the radius in DIPs.
            const float kx = static_cast<float>(captureW) / static_cast<float>(std::max<UINT>(1, surfaceW));
            const float ky = static_cast<float>(captureH) / static_cast<float>(std::max<UINT>(1, surfaceH));
            const float k = std::max(0.01f, std::min(kx, ky));

            blurEffect->SetInput(0, captureBmp.Get());
            blurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, blurStdDev * uiScale * k);
            blurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            // SPEED is the box-blur approximation: at this radius the difference
            // is invisible behind the tint, and BALANCED costs several ms a frame.
            blurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);

            D2D1_MATRIX_3X2_F saved;
            dc->GetTransform(&saved);
            // Screen image, not UI geometry: fill the target exactly once.
            dc->SetTransform(D2D1::Matrix3x2F::Scale(1.f / kx, 1.f / ky));
            dc->DrawImage(blurEffect.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
            dc->SetTransform(saved);
        }

        // Smoked glass tint gradient + subtle top-left liquid amethyst refraction sheen
        fillLinearGrad(r, 0.f, tintTop, tintBot, true);

        // Specular top-left purple-violet liquid glass refraction highlight (signature melora glow!)
        drawRadialGlow(r.x + r.w * 0.24f, r.y + r.h * 0.08f, r.w * 0.42f, r.h * 0.36f,
            Color::FromRGB(168, 92, 255, 42), Color::FromRGB(168, 92, 255, 0));
        drawRadialGlow(r.x + r.w * 0.78f, r.y + r.h * 0.88f, r.w * 0.38f, r.h * 0.32f,
            Color::FromRGB(142, 72, 230, 24), Color::FromRGB(142, 72, 230, 0));

        dc->PopLayer();

        // Crisp liquid-glass rim border (brighter top-left specular edge -> softer bottom-right edge)
        if (ID2D1LinearGradientBrush *rim = getLinearGrad(rimTopLeft.d2d(alpha), rimBotRight.d2d(alpha))) {
            rim->SetStartPoint(D2D1::Point2F(r.x, r.y));
            rim->SetEndPoint(D2D1::Point2F(r.right(), r.bottom()));
            dc->DrawRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), rim, 1.15f);
        }
    }

    void setColor(const Color& c, float aMul = 1.f) { if (brush) brush->SetColor(c.d2d(aMul)); }

    void pushClip(const Rect& r) {
        if (!dc) return;
        dc->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        clipDepth++;
    }
    void popClip() {
        if (!dc || clipDepth <= 0) return;
        dc->PopAxisAlignedClip();
        clipDepth--;
    }

    void fillRect(const Rect& r, const Color& c) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->FillRectangle(r.d2d(), brush.Get());
    }
    void strokeRect(const Rect& r, const Color& c, float w = 1.f) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->DrawRectangle(r.d2d(), brush.Get(), w);
    }
    void fillRoundedRect(const Rect& r, float rad, const Color& c) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), rad, rad), brush.Get());
    }
    void strokeRoundedRect(const Rect& r, float rad, const Color& c, float w = 1.f) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(r.d2d(), rad, rad), brush.Get(), w);
    }
    static bool SameColor(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b) {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }

    ID2D1LinearGradientBrush *getLinearGrad(const D2D1_COLOR_F &d0, const D2D1_COLOR_F &d1) {
        for (auto &slot : linGrads)
            if (slot.brush && SameColor(slot.c0, d0) && SameColor(slot.c1, d1))
                return slot.brush.Get();
        D2D1_GRADIENT_STOP stops[2] = {{0.f, d0}, {1.f, d1}};
        ComPtr<ID2D1GradientStopCollection> col;
        if (FAILED(dc->CreateGradientStopCollection(stops, 2, &col)))
            return nullptr;
        auto props = D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1));
        auto &slot = linGrads[linNext];
        linNext = (linNext + 1) % kGradSlots;
        slot.brush.Reset();
        if (FAILED(dc->CreateLinearGradientBrush(props, col.Get(), &slot.brush)))
            return nullptr;
        slot.c0 = d0;
        slot.c1 = d1;
        return slot.brush.Get();
    }

    ID2D1RadialGradientBrush *getRadialGrad(const D2D1_COLOR_F &d0, const D2D1_COLOR_F &d1) {
        for (auto &slot : radGrads)
            if (slot.brush && SameColor(slot.c0, d0) && SameColor(slot.c1, d1))
                return slot.brush.Get();
        D2D1_GRADIENT_STOP stops[2] = {{0.f, d0}, {1.f, d1}};
        ComPtr<ID2D1GradientStopCollection> col;
        if (FAILED(dc->CreateGradientStopCollection(stops, 2, &col)))
            return nullptr;
        auto props = D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1.f, 1.f);
        auto &slot = radGrads[radNext];
        radNext = (radNext + 1) % kGradSlots;
        slot.brush.Reset();
        if (FAILED(dc->CreateRadialGradientBrush(props, col.Get(), &slot.brush)))
            return nullptr;
        slot.c0 = d0;
        slot.c1 = d1;
        return slot.brush.Get();
    }

    void fillLinearGrad(const Rect& r, float rad, const Color& c0, const Color& c1, bool vert = true) {
        if (!dc) return;
        ID2D1LinearGradientBrush *grad = getLinearGrad(c0.d2d(), c1.d2d());
        if (!grad) return;
        grad->SetStartPoint(D2D1::Point2F(r.x, r.y));
        grad->SetEndPoint(vert ? D2D1::Point2F(r.x, r.bottom()) : D2D1::Point2F(r.right(), r.y));
        if (rad > 0.f) dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), rad, rad), grad);
        else dc->FillRectangle(r.d2d(), grad);
    }
    void drawRadialGlow(float cx, float cy, float rx, float ry, const Color& inner, const Color& outer) {
        if (!dc) return;
        ID2D1RadialGradientBrush *rad = getRadialGrad(inner.d2d(), outer.d2d());
        if (!rad) return;
        rad->SetCenter(D2D1::Point2F(cx, cy));
        rad->SetGradientOriginOffset(D2D1::Point2F(0, 0));
        rad->SetRadiusX(rx);
        rad->SetRadiusY(ry);
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), rad);
    }
    void drawLine(float x1, float y1, float x2, float y2, const Color& c, float w = 1.f) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush.Get(), w);
    }
    void fillCircle(float cx, float cy, float rad, const Color& c) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), brush.Get());
    }
    void strokeCircle(float cx, float cy, float rad, const Color& c, float w = 1.f) {
        if (!dc || c.a <= 0.001f) return;
        setColor(c);
        dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), brush.Get(), w);
    }
    void fillPolygon(const std::vector<Vec2>& pts, const Color& c) {
        if (!dc || !d2dFactory || pts.size() < 3 || c.a <= 0.001f) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(d2dFactory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        sink->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < pts.size(); ++i) sink->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        setColor(c);
        dc->FillGeometry(geo.Get(), brush.Get());
    }
    void strokePolyline(const std::vector<Vec2>& pts, const Color& c, float w = 1.f, bool closed = false) {
        if (!dc || !d2dFactory || pts.size() < 2 || c.a <= 0.001f) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(d2dFactory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        sink->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < pts.size(); ++i) sink->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        sink->Close();
        setColor(c);
        ComPtr<ID2D1StrokeStyle> ss;
        d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &ss);
        dc->DrawGeometry(geo.Get(), brush.Get(), w, ss.Get());
    }

    // Draws an embedded premultiplied-BGRA array (see ui_logo.hpp) scaled into
    // dest. The bitmap is created once and reused for that same array.
    void drawBitmapBGRA(const uint8_t* bgra, int w, int h, const Rect& dest, float opacity = 1.f) {
        if (!dc || !bgra || w <= 0 || h <= 0 || opacity <= 0.001f) return;
        if (assetSrc != bgra || !assetBmp)
        {
            assetBmp.Reset();
            assetSrc = nullptr;
            D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.f, 96.f);
            if (FAILED(dc->CreateBitmap(D2D1::SizeU((UINT32)w, (UINT32)h), bgra,
                                        (UINT32)w * 4, props, &assetBmp)))
                return;
            assetSrc = bgra;
        }
        D2D1_RECT_F d = dest.d2d();
        dc->DrawBitmap(assetBmp.Get(), &d, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    // Decodes one WebP file into a D2D bitmap. WebP has no GDI+ decoder, but
    // Windows ships a WIC codec for it; the machine has "Microsoft Webp Decoder".
    // `maxEdge` caps the decoded edge: a 64 px card and a 280 px preview want
    // very different amounts of memory per file.
    bool loadIconFile(const std::wstring& path, IconSlot& slot, UINT maxEdge = 128) {
        if (!dc) return false;
        if (!wicFactory) {
            // WIC is a COM server; the render thread has never talked to COM
            // before this point. S_FALSE and RPC_E_CHANGED_MODE are both fine:
            // the apartment exists either way.
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(&wicFactory));
            if (FAILED(hr) || !wicFactory) return false;
        }
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wicFactory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnDemand, &dec)))
            return false;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(dec->GetFrame(0, &frame))) return false;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wicFactory->CreateFormatConverter(&conv))) return false;
        if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.f, WICBitmapPaletteTypeCustom)))
            return false;
        UINT w = 0, h = 0;
        if (FAILED(conv->GetSize(&w, &h)) || !w || !h || w > 4096 || h > 4096) return false;
        // Cards draw these at 64 px; decoding at native size would keep a few
        // hundred megabytes of D2D bitmaps alive for no visible gain.
        IWICBitmapSource *src = conv.Get();
        ComPtr<IWICBitmapScaler> scaler;
        const UINT kMaxIconEdge = maxEdge;
        if (w > kMaxIconEdge || h > kMaxIconEdge) {
            const float s = (float)kMaxIconEdge / (float)(w > h ? w : h);
            const UINT sw = (UINT)(w * s + .5f), sh = (UINT)(h * s + .5f);
            if (SUCCEEDED(wicFactory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(conv.Get(), sw, sh, WICBitmapInterpolationModeFant))) {
                src = scaler.Get();
                w = sw;
                h = sh;
            }
        }
        std::vector<uint8_t> px((size_t)w * (size_t)h * 4);
        if (FAILED(src->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) return false;
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.f, 96.f);
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, props, &slot.bmp))) return false;
        slot.w = (int)w;
        slot.h = (int)h;
        return true;
    }

    // Drops the coldest quarter of a full icon cache. A wholesale clear() forced
    // every visible row to decode again on the very next frame, which is a
    // decode storm exactly when the grid scrolls past `cap` distinct rows.
    static void evictCold(std::unordered_map<std::string, IconSlot>& cache, size_t cap) {
        const size_t drop = std::max<size_t>(1, cap / 4);
        std::vector<std::pair<ULONGLONG, std::string>> cold;
        cold.reserve(cache.size());
        for (const auto& kv : cache) cold.emplace_back(kv.second.lastUse, kv.first);
        const size_t n = std::min(drop, cold.size());
        if (!n) {
            cache.clear();
            return;
        }
        std::nth_element(cold.begin(), cold.begin() + (n - 1), cold.end());
        for (size_t i = 0; i < n; ++i) cache.erase(cold[i].second);
    }

    // Resolves and caches the bitmap behind one row. Split out of the draw call
    // because the preview panel has to know the real aspect before it can size
    // the backdrop to the art instead of to a guessed shape.
    IconSlot* touchIcon(int type, uint32_t item, UINT maxEdge,
                        std::unordered_map<std::string, IconSlot>& cache,
                        size_t cap, bool hd) {
        if (!dc || iconDir.empty() || type <= 0 || item == 0) return nullptr;
        char stem[48];
        snprintf(stem, sizeof(stem), "%d_%u", type, (unsigned)item);
        std::string key(stem);
        if (hd) key += "#hd";
        auto it = cache.find(key);
        if (it == cache.end()) {
            if (cache.size() >= cap) evictCold(cache, cap);
            it = cache.emplace(key, IconSlot{}).first;
        }
        IconSlot& slot = it->second;
        // A miss is retried every few seconds: Python streams the files in
        // behind the open menu, so the row that was empty has to fill itself.
        const ULONGLONG now = GetTickCount64();
        if (!slot.bmp && (!slot.tried || now >= slot.nextTry)) {
            slot.tried = true;
            slot.bmp.Reset();
            slot.w = slot.h = 0;
            // <stem>_xl.webp is the 1752x1000 promo art Python pulls for
            // heroes; everything else only ever has the 128 px CDN icon.
            if (hd)
                loadIconFile(iconDir + L"\\" + toWide(stem) + L"_xl.webp", slot, maxEdge);
            if (!slot.bmp || slot.w <= 0 || slot.h <= 0)
                loadIconFile(iconDir + L"\\" + toWide(stem) + L".webp", slot, maxEdge);
            slot.nextTry = now + 4000;
        }
        if (!slot.bmp || slot.w <= 0 || slot.h <= 0) return nullptr;
        slot.lastUse = now;
        // The XL art lands seconds after the icon. Upgrade the slot in place
        // instead of waiting for the cache to evict the 128 px fallback.
        if (hd && slot.w <= 160 && now >= slot.nextTry) {
            slot.nextTry = now + 4000;
            IconSlot xl;
            if (loadIconFile(iconDir + L"\\" + toWide(stem) + L"_xl.webp", xl, maxEdge) &&
                xl.w > slot.w) {
                slot.bmp = xl.bmp;
                slot.w = xl.w;
                slot.h = xl.h;
            }
        }
        return &slot;
    }

    // Where the row's art actually lands inside `box`, keeping its own aspect
    // and never stretching a 128 px icon past 1.75x. False when there is no
    // file yet, so callers can draw their placeholder at the classic shape.
    bool skinIconFit(int type, uint32_t item, const Rect& box, Rect& out) {
        IconSlot* slot = touchIcon(type, item, 512, iconCacheLarge, 24, true);
        if (!slot || box.w <= 0.f || box.h <= 0.f) return false;
        const float ar = (float)slot->w / (float)slot->h;
        float w = box.w, h = w / ar;
        if (h > box.h) { h = box.h; w = h * ar; }
        if (w > (float)slot->w * 1.75f) { w = (float)slot->w * 1.75f; h = w / ar; }
        out = {box.x + (box.w - w) * .5f, box.y + (box.h - h) * .5f, w, h};
        return true;
    }

    // Draws ipc/skin_icons/<type>_<item>.webp contained in `box`.
    // Returns false when there is no image, so callers can fall back to a swatch.
    // `maxEdge` picks the decode size and with it the cache: 64 px for the
    // inline card thumb, 512 px for the preview panel (a 128 px bitmap scaled
    // up to 280 px is visibly mush).
    bool drawSkinIconEx(int type, uint32_t item, const Rect& box, float opacity,
                        UINT maxEdge, std::unordered_map<std::string, IconSlot>& cache,
                        size_t cap, bool hd = false) {
        if (box.w <= 0.f || box.h <= 0.f) return false;
        IconSlot* slot = touchIcon(type, item, maxEdge, cache, cap, hd);
        if (!slot) return false;
        const float ar = (float)slot->w / (float)slot->h;
        float w = box.w, h = w / ar;
        if (h > box.h) { h = box.h; w = h * ar; }
        if (hd && w > (float)slot->w * 1.75f) { w = (float)slot->w * 1.75f; h = w / ar; }
        Rect d = {box.x + (box.w - w) * .5f, box.y + (box.h - h) * .5f, w, h};
        D2D1_RECT_F dd = d.d2d();
        dc->DrawBitmap(slot->bmp.Get(), &dd, opacity,
                       hd ? D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC
                          : D2D1_INTERPOLATION_MODE_LINEAR);
        return true;
    }

    bool drawSkinIcon(int type, uint32_t item, const Rect& box, float opacity = 1.f) {
        // The card thumb is 64x40: decoding the 128 px file was four times the
        // pixels and four times the D2D memory for nothing visible.
        return drawSkinIconEx(type, item, box, opacity, 64, iconCache, 2048);
    }

    // Preview art: fewer, larger bitmaps. 512 px keeps the panel crisp at the
    // 272 px box without holding the whole catalog at full resolution.
    bool drawSkinIconLarge(int type, uint32_t item, const Rect& box, float opacity = 1.f) {
        return drawSkinIconEx(type, item, box, opacity, 512, iconCacheLarge, 24, true);
    }

    static std::wstring toWide(const std::string& s) {
        if (s.empty()) return L"";
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        std::wstring ws(n, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &ws[0], n);
        return ws;
    }

    float measureW(const std::string& text, Font f) {
        if (!dwriteFactory || text.empty() || !fonts[(int)f]) return 0.f;
        std::wstring ws = toWide(text);
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwriteFactory->CreateTextLayout(ws.c_str(), (UINT32)ws.size(), fonts[(int)f].Get(), 2000.f, 60.f, &layout))) return 0.f;
        DWRITE_TEXT_METRICS m = {};
        layout->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    }

    void drawText(const std::string& text, const Rect& box, const Color& c,
                  Font f = Font::Body14, Align align = Align::Left, bool ellipsis = false) {
        if (!dc || !dwriteFactory || text.empty() || c.a <= 0.001f || !fonts[(int)f]) return;
        auto& fmt = fonts[(int)f];
        fmt->SetTextAlignment(align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                            : (align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING));
        std::wstring ws = toWide(text);
        setColor(c);
        D2D1_RECT_F dr = D2D1::RectF(std::floor(box.x), std::floor(box.y), std::floor(box.right()), std::floor(box.bottom()));
        if (ellipsis) {
            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(dwriteFactory->CreateTextLayout(ws.c_str(), (UINT32)ws.size(), fmt.Get(),
                std::max(1.f, box.w), std::max(1.f, box.h), &layout))) {
                DWRITE_TRIMMING tr = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                ComPtr<IDWriteInlineObject> sign;
                dwriteFactory->CreateEllipsisTrimmingSign(fmt.Get(), &sign);
                layout->SetTrimming(&tr, sign.Get());
                dc->DrawTextLayout(D2D1::Point2F(std::floor(box.x), std::floor(box.y)), layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                return;
            }
        }
        dc->DrawText(ws.c_str(), (UINT32)ws.size(), fmt.Get(), dr, brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
};

} // namespace melora
