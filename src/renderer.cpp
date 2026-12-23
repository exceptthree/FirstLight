#include "renderer.hpp"
#include "shaders.hpp"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <utility>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

namespace fl {
#ifdef FIRSTLIGHT_RENDER_TESTS
namespace test { HRESULT presentOverride(); bool inactive(); }
#endif

// This borrowed handle is for the calling thread's own desktop only.
// UOI_IO tells us if Windows currently sends input to that desktop.
std::wstring inputDesktopState() {
#ifdef FIRSTLIGHT_RENDER_TESTS
    if (test::inactive()) return L"inactive";
#endif
    HDESK h = GetThreadDesktop(GetCurrentThreadId());
    if (!h) return L"thread-error-" + std::to_wstring(GetLastError());
    wchar_t name[128]{};
    DWORD bytes = 0;
    if (!GetUserObjectInformationW(h, UOI_NAME, name, sizeof(name), &bytes))
        return L"name-error-" + std::to_wstring(GetLastError());
    if (_wcsicmp(name,L"Default") != 0) return L"other";
    BOOL active = FALSE;
    if (!GetUserObjectInformationW(h, UOI_IO, &active, sizeof(active), &bytes))
        return L"io-error-" + std::to_wstring(GetLastError());
    return active ? L"default" : L"inactive";
}
namespace {
using Microsoft::WRL::ComPtr;

std::wstring hexCode(HRESULT hr) {
    wchar_t out[16]{};
    swprintf(out, 16, L"0x%08lX", static_cast<unsigned long>(hr));
    return out;
}

std::wstring focusState(HWND hwnd) {
    HWND fg = GetForegroundWindow();
    return !fg ? L"none" : fg == hwnd ? L"self" : L"other";
}

// Activation controls keyboard input. During login it can lag behind display.
// Only inspect the ordinary user desktop. Never try to switch desktops.
const wchar_t* visibilityProblem(HWND hwnd, int width, int height, std::wstring& input) {
    input = inputDesktopState();
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return L"hidden window";
    if (input != L"default") return L"input desktop unavailable";
    DWORD cloaked = 0;
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
        return L"window cloaked or DWM state unavailable";
    RECT rect{};
    if (!GetClientRect(hwnd, &rect) || rect.right != width || rect.bottom != height)
        return L"client area changed";
    POINT origin{};
    if (!ClientToScreen(hwnd, &origin)) return L"client position unavailable";
    for (int y : {1,5,9}) for (int x : {1,5,9}) {
        POINT p{origin.x + width * x / 10, origin.y + height * y / 10};
        if (!MonitorFromPoint(p, MONITOR_DEFAULTTONULL)) return L"window offscreen";
        if (GetAncestor(WindowFromPoint(p), GA_ROOT) != hwnd) return L"window covered";
    }
    return nullptr;
}

bool processWindowMessages(HWND window) {
    MSG msg{};
    for (int i = 0; i < 32 && PeekMessageW(&msg, window, 0, 0, PM_REMOVE); ++i) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_CLOSE || msg.message == WM_LBUTTONDOWN || !IsWindow(window)
            || (msg.message == WM_KEYDOWN && (msg.wParam == VK_ESCAPE || msg.wParam == VK_SPACE)))
            return false;
    }
    return true;
}
}

std::wstring displayState(HWND hwnd) {
    return L"input=" + inputDesktopState() + L" fg=" + focusState(hwnd);
}

struct Renderer::Impl {
    HWND hwnd{};
    bool fill = true;
    bool warp = false;
    int width = 0, height = 0, texW = 0, texH = 0;
    std::wstring problem, report;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;

    ~Impl() {
        if (context) context->ClearState();
    }

    bool fail(std::wstring s) {
        problem = std::move(s);
        return false;
    }
    bool status(const wchar_t* what, HRESULT hr) {
        if (hr == S_OK) return true;
        std::wstring s = std::wstring(what) + L"=" + hexCode(hr);
        if (device && (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET))
            s += L" reason=" + hexCode(device->GetDeviceRemovedReason());
        return fail(std::move(s));
    }

    bool createDevice() {
        const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = D3D11CreateDevice(nullptr, warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
            nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, ARRAYSIZE(levels),
            D3D11_SDK_VERSION, &device, nullptr, &context);
        return status(L"D3D11CreateDevice", hr);
    }

    bool bindTarget(){
        ComPtr<ID3D11Texture2D> back;
        return status(L"GetBuffer", swap->GetBuffer(0, IID_PPV_ARGS(&back)))
            && status(L"CreateRenderTargetView",device->CreateRenderTargetView(back.Get(),nullptr,&target));
    }

    bool syncSize(bool& resized){
        resized=false;
        RECT r{};
        if(!swap||!GetClientRect(hwnd,&r)||r.right<=0||r.bottom<=0)return fail(L"invalid display area");
        if(r.right==width&&r.bottom==height)return true;
        // The immediate context and the view both hold the old back buffer.
        context->OMSetRenderTargets(0,nullptr,nullptr);
        target.Reset();
        context->Flush();
        if(!status(L"ResizeBuffers",swap->ResizeBuffers(0,r.right,r.bottom,DXGI_FORMAT_UNKNOWN,0))
            ||!bindTarget())return false;
        width=r.right;height=r.bottom;
        report=backend();
        resized=true;
        return true;
    }

    bool setup() {
        RECT r{};
        if (!GetClientRect(hwnd, &r) || r.right <= 0 || r.bottom <= 0)
            return fail(L"empty client area");
        width = r.right;
        height = r.bottom;
        report = backend();
        if (!device && !createDevice()) return false;
        ComPtr<IDXGIDevice1> dx;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (!status(L"IDXGIDevice1", device.As(&dx))
            || !status(L"GetAdapter", dx->GetAdapter(&adapter))
            || !status(L"IDXGIFactory2", adapter->GetParent(IID_PPV_ARGS(&factory))))
            return false;
        dx->SetMaximumFrameLatency(1);

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = width;
        desc.Height = height;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (!status(L"CreateSwapChainForHwnd",
            factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &swap))) return false;
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        if (!bindTarget())return false;

        if (!status(L"CreateVertexShader",
                device->CreateVertexShader(shaders::vertex, sizeof(shaders::vertex), nullptr, &vs))
            || !status(L"CreatePixelShader",
                device->CreatePixelShader(shaders::pixel, sizeof(shaders::pixel), nullptr, &ps)))
            return false;
        D3D11_SAMPLER_DESC sm{};
        sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sm.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sm.MaxAnisotropy = 1;
        sm.MaxLOD = D3D11_FLOAT32_MAX;
        if (!status(L"CreateSamplerState", device->CreateSamplerState(&sm, &sampler))) return false;
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->PSSetShader(ps.Get(), nullptr, 0);
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        return true;
    }

    bool upload(const Frame& f) {
        if (!context || !swap || !sampler) return fail(L"renderer not initialized");
        if (f.width <= 0 || f.height <= 0 || f.width > 16384 || f.height > 16384
            || f.bgra.size() != size_t(f.width) * f.height * 4)
            return fail(L"invalid BGRA frame");
        if (texW != f.width || texH != f.height) {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = f.width;
            td.Height = f.height;
            td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.Usage = D3D11_USAGE_DYNAMIC;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ComPtr<ID3D11Texture2D> newTex;
            ComPtr<ID3D11ShaderResourceView> newView;
            if (!status(L"CreateTexture2D", device->CreateTexture2D(&td, nullptr, &newTex))
                || !status(L"CreateShaderResourceView",
                    device->CreateShaderResourceView(newTex.Get(), nullptr, &newView))) return false;
            texture = std::move(newTex);
            view = std::move(newView);
            texW = f.width;
            texH = f.height;
        }
        D3D11_MAPPED_SUBRESOURCE map{};
        if (!status(L"Map", context->Map(texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
        const size_t row = size_t(f.width) * 4;
        if (row == map.RowPitch) {
            std::memcpy(map.pData, f.bgra.data(), f.bgra.size());
        } else {
            auto* dst = static_cast<unsigned char*>(map.pData);
            for (int y = 0; y < f.height; ++y)
                std::memcpy(dst + size_t(y) * map.RowPitch, f.bgra.data()+size_t(y)*row, row);
        }
        context->Unmap(texture.Get(), 0);
        return true;
    }

    Submission draw() {
        // A single triangle spans the image. Clipping the centered viewport
        // also crops it in fill mode without touching the CPU pixels.
        const float sx = float(width) / texW;
        const float sy = float(height) / texH;
        const float scale = fill ? std::max(sx, sy) : std::min(sx, sy);
        const float w = scale * texW, h = scale * texH;
        if (w > 32767 || h > 32767) {
            fail(L"frame aspect ratio outside viewport limits");
            return Submission::Failed;
        }
        D3D11_VIEWPORT vp{(width - w) / 2, (height - h) / 2, w, h, 0.0f, 1.0f};
        context->RSSetViewports(1, &vp);
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        constexpr float black[4]{0,0,0,1};
        if (!fill) context->ClearRenderTargetView(target.Get(), black);
        context->PSSetShaderResources(0, 1, view.GetAddressOf());
        context->Draw(3, 0);
        HRESULT hr = S_OK;
#ifdef FIRSTLIGHT_RENDER_TESTS
        hr = test::presentOverride();
#endif
        if (hr == S_OK) hr = swap->Present(1, 0);
        if (hr == DXGI_STATUS_OCCLUDED) return Submission::Occluded;
        return status(L"Present", hr) ? Submission::Submitted : Submission::Failed;
    }

    std::wstring backend() const {
        return std::wstring(warp ? L"WARP " : L"D3D11 ") + std::to_wstring(width)
                 + L"x" + std::to_wstring(height);
    }

    bool confirm(const Frame& f, int timeoutMs, bool lastFrame = false) {
        if (timeoutMs <= 0) return fail(L"no presentation budget");
        const auto deadline = GetTickCount64() + static_cast<ULONGLONG>(timeoutMs);
        report = backend();
        // Exclude any frame queued while hidden and all previous attempts.
        UINT baseline = 0;
        if (!status(L"GetLastPresentCount(initial)", swap->GetLastPresentCount(&baseline))) return false;
        report += L" baseline=" + std::to_wstring(baseline) + L" initialFg=" + focusState(hwnd);
        if (!upload(f)) return false;
        DXGI_FRAME_STATISTICS stats{};
        // Prime the sequence. The initial sample can be DISJOINT by design.
        HRESULT hr = swap->GetFrameStatistics(&stats);
        if (hr != S_OK && hr != DXGI_ERROR_FRAME_STATISTICS_DISJOINT)
            return status(L"GetFrameStatistics(initial)", hr);
        UINT firstId = 0, lastId = 0;
        ULONGLONG nextDraw = 0;
        std::wstring input;
        const wchar_t* firstBlock = nullptr;
        auto blockedNow = [&]() {
            const auto* reason = visibilityProblem(hwnd, width, height, input);
            if (reason && !firstBlock) {
                firstBlock = reason;
                report += L" firstBlock=[" + std::wstring(reason) + L"] initialInput=" + input;
            }
            return reason;
        };
        auto visibility = [&]() { return L" input=" + input + L" fg=" + focusState(hwnd); };
        const wchar_t* lastProblem = L"first-frame display confirmation timed out";
        while (GetTickCount64() < deadline) {
            if (!processWindowMessages(hwnd)) return fail(L"cancelled");
            if (const auto* blocked = blockedNow()) {
                // A later desktop switch must be followed by a fresh presentation.
                if (lastId) baseline = lastId;
                firstId = 0;
                lastProblem = blocked;
                Sleep(5);
                continue;
            }
            if (!firstId || GetTickCount64() >= nextDraw) {
                // All queued IDs contain precisely the same cached frame. A
                // refresh with another copy handles a dropped initial present.
                const auto result = draw();
                if (result == Submission::Failed) return false;
                if (result == Submission::Occluded) {
                    // No frame was displayed. Discard every prior candidate
                    // and require a new successful Present after the switch.
                    if (!status(L"GetLastPresentCount(occluded)",swap->GetLastPresentCount(&baseline))) return false;
                    firstId = 0;
                    lastProblem = L"DXGI_STATUS_OCCLUDED";
                    Sleep(20);
                    continue;
                }
                if (!status(L"GetLastPresentCount", swap->GetLastPresentCount(&lastId))) return false;
                if (lastId <= baseline) return fail(L"no fresh present ID" + visibility());
                if (!firstId) firstId = lastId;
                nextDraw = GetTickCount64() + 50;
            }
            if (!status(L"DwmFlush", DwmFlush())) return false;
            hr = swap->GetFrameStatistics(&stats);
            if (hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT) {
                baseline = lastId;
                firstId = 0;
                lastProblem = L"DXGI frame statistics disjoint";
                continue;
            }
            if (!status(L"GetFrameStatistics", hr)) return false;
            // In the full-screen trace the presentation ID advances at
            // the end but PresentRefreshCount stays zero. For the tail
            // only, require a matching fresh ID, DwmFlush and both window
            // checks. The stricter proof for starting playback is unchanged.
            if (!firstId || stats.PresentCount < firstId || stats.PresentCount > lastId
                || (!lastFrame && !stats.PresentRefreshCount)) {
                lastProblem = L"no matching presentation";
                Sleep(1);
                continue;
            }
            if (auto* blocked = blockedNow()) {
                lastProblem = blocked;
                baseline = lastId;
                firstId = 0;
                continue;
            }
            if (GetTickCount64() >= deadline) return fail(L"first-frame deadline expired");
            report += L" presented=" + std::to_wstring(stats.PresentCount)
                    + L" refresh=" + std::to_wstring(stats.PresentRefreshCount)
                    + L" submitted=" + std::to_wstring(firstId) + L".." + std::to_wstring(lastId)
                    + visibility();
            return true;
        }
        return fail(std::wstring(lastProblem) + L" submitted=" + std::to_wstring(lastId)
            + L" seen=" + std::to_wstring(stats.PresentCount)
            + L" refresh=" + std::to_wstring(stats.PresentRefreshCount) + visibility());
    }
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;
bool Renderer::warmDevice(bool hardware) {
    impl_ = std::make_unique<Impl>();
    impl_->warp = !hardware;
    return impl_->createDevice();
}
bool Renderer::init(HWND hwnd, bool hardware, bool fill) {
    // An unlock can invalidate the adapter. Discard stale resources and
    // fall back to the previous fresh-device path if attachment fails.
    if (impl_->device && !impl_->hwnd && impl_->warp == !hardware &&
        impl_->device->GetDeviceRemovedReason() == S_OK) {
        impl_->hwnd = hwnd;
        impl_->fill = fill;
        if (impl_->setup()) return true;
    }
    for (bool useGPU = hardware; ; useGPU = false) {
        impl_ = std::make_unique<Impl>();
        impl_->hwnd = hwnd;
        impl_->fill = fill;
        impl_->warp = !useGPU;
        if (impl_->setup()) return true;
        if (!useGPU) return false;
    }
}
bool Renderer::syncSize(bool& resized){
    impl_->problem.clear();
    return impl_->syncSize(resized);
}
bool Renderer::confirmFirst(const Frame& f, int timeoutMs) {
    impl_->problem.clear();
    return impl_->confirm(f, timeoutMs);
}
bool Renderer::confirmLast(const Frame& f, int timeoutMs) {
    impl_->problem.clear();
    return impl_->confirm(f, timeoutMs, true);
}
Submission Renderer::prefill(const Frame& f) {
    impl_->problem.clear();
    if (!impl_->upload(f)) return Submission::Failed;
    return impl_->draw();
}
bool Renderer::present(const Frame& f) {
    auto result = prefill(f);
    if (result == Submission::Occluded) return impl_->fail(L"DXGI_STATUS_OCCLUDED during playback");
    return result == Submission::Submitted;
}
std::wstring Renderer::error() const { return impl_->problem; }
std::wstring Renderer::stats() const { return impl_->report; }
}
