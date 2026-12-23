// Exercise the real swap chain without activating a window or starting the shell.
#include "../src/renderer.hpp"
#include <cstdio>
#include <cwchar>
#include <dxgi.h>

// Only the test build of renderer.cpp calls these hooks. A negative count
// sustains a fault until the next case. All other presents use the real GPU.
namespace fl::test {
struct Faults {
    HRESULT status = S_OK;
    int blockedPresents = 0, blockedInputs = 0;
    int presents = 0, inputs = 0;
} faults;

HRESULT presentOverride() {
    ++faults.presents;
    return faults.blockedPresents < 0 || faults.presents <= faults.blockedPresents
        ? faults.status : S_OK;
}

bool inactive() {
    ++faults.inputs;
    return faults.blockedInputs < 0 || faults.inputs <= faults.blockedInputs;
}
}

namespace {
struct Window {
    HWND h;
    ~Window() { if (h) DestroyWindow(h); }
};

HWND popup(const wchar_t* name, int width, int height, HBRUSH brush = nullptr) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = name;
    wc.hbrBackground = brush;
    if (!RegisterClassW(&wc)) return nullptr;
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        name, L"", WS_POPUP, 0, 0, width, height, nullptr, nullptr, wc.hInstance, nullptr);
}

bool showAt(HWND h, int x, int y) {
    return SetWindowPos(h, HWND_TOPMOST, x, y, 0, 0,
        SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW) && UpdateWindow(h);
}

unsigned long counter(const std::wstring& stats, const wchar_t* key) {
    const auto pos = stats.rfind(key);
    if (pos == std::wstring::npos) throw L"missing presentation counter";
    const auto start = stats.c_str() + pos + std::wcslen(key);
    wchar_t* end = nullptr;
    const auto n = std::wcstoul(start, &end, 10);
    if (start == end) throw L"invalid presentation counter";
    return n;
}
}

int wmain() {
    using fl::test::faults;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    constexpr int w = 320, h = 200, edge = 28;
    const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    Window video{popup(L"FirstLight.RenderTest", w, h)};
    Window cover{popup(L"FirstLight.CoverTest", edge, edge, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)))};
    fl::Renderer render;
    fl::Frame frame{w, h, 0, {}};
    for (int i = 0; i < w * h; ++i) frame.bgra.insert(frame.bgra.end(), {95, 64, 32, 255});
    unsigned long previous = 0;
    auto checkFocus = [&] {
        HWND fg = GetForegroundWindow();
        if (fg == video.h || fg == cover.h) throw L"test window took focus";
    };
    auto reject = [&](const wchar_t* label, const wchar_t* reason = nullptr) {
        if (render.confirmFirst(frame, 180) ||
            (reason && render.error().find(reason) == std::wstring::npos)) throw label;
        checkFocus();
        std::wprintf(L"PASS rejected %ls | %ls\n", label, render.error().c_str());
    };
    auto confirm = [&](const wchar_t* label, bool resized = false) {
        checkFocus();
        if (!render.confirmFirst(frame, 1800)) throw label;
        checkFocus();
        const auto stats = render.stats();
        const auto baseline = counter(stats, L"baseline=");
        const auto id = counter(stats, L"presented=");
        if (!previous && baseline != 0) throw L"occluded prefill advanced the baseline";
        // ResizeBuffers can start a different DXGI presentation sequence.
        if ((!resized && baseline < previous) || id <= baseline) throw L"stale presentation";
        previous = id;
        std::wprintf(L"PASS %ls baseline=%lu presented=%lu\n", label, baseline, id);
    };
    try {
        if (!video.h || !cover.h || !render.init(video.h, true, true)) throw L"setup";
        faults = {DXGI_STATUS_OCCLUDED, 1};
        if (render.prefill(frame) != fl::Submission::Occluded || faults.presents != 1)
            throw L"hidden prefill must defer on DXGI_STATUS_OCCLUDED";
        faults = {};
        reject(L"hidden", L"hidden");
        if (!showAt(video.h, x, y)) throw L"show video";
        confirm(L"visible after occluded hidden prefill");

        faults = {DXGI_STATUS_OCCLUDED, 2};
        confirm(L"transient visible occlusion");
        if (faults.presents <= 2) throw L"occlusion did not require a fresh present";
        faults = {DXGI_STATUS_OCCLUDED, -1};
        reject(L"persistent visible occlusion");
        if (faults.presents < 2) throw L"occlusion was not retried";

        faults = {.blockedInputs = 3};
        confirm(L"transient inactive desktop");
        if (faults.inputs <= 3 || !faults.presents) throw L"desktop readiness not rechecked";
        faults = {.blockedInputs = -1};
        reject(L"persistent inactive desktop");
        if (faults.inputs < 2 || faults.presents) throw L"invalid inactive desktop handling";

        faults = {DXGI_ERROR_DEVICE_REMOVED, 1};
        if (render.prefill(frame) != fl::Submission::Failed || render.error().empty())
            throw L"device removal ignored during prefill";
        faults = {DXGI_ERROR_DEVICE_REMOVED, 1};
        reject(L"device removed during confirmation");
        if (faults.presents != 1 || render.error().empty()) throw L"device removal was not fatal";

        faults = {};
        confirm(L"fresh frame after simulated failures");
        for (int percent : {50, 10}) {
            POINT p{x + w * percent / 100, y + h * percent / 100};
            if (!showAt(cover.h, p.x - edge / 2, p.y - edge / 2) || WindowFromPoint(p) != cover.h)
                throw L"position cover";
            if (percent == 10 && WindowFromPoint({x + w / 2, y + h / 2}) != video.h)
                throw L"corner probe needs an uncovered center";
            reject(percent == 50 ? L"center cover" : L"corner cover", L"covered");
            ShowWindow(cover.h, SW_HIDE);
            confirm(L"uncovered window");
        }

        auto resizeAndConfirm = [&](int width, int height) {
            if (!SetWindowPos(video.h, nullptr, 0, 0, width, height,
                              SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
                throw L"resize video window";
            bool resized = false;
            if (!render.syncSize(resized) || !resized) throw L"swap chain did not resize";
            if (!render.syncSize(resized) || resized) throw L"unchanged size triggered resize";
            const auto size = std::to_wstring(width) + L"x" + std::to_wstring(height);
            if (render.stats().find(size) == std::wstring::npos) throw L"wrong swap chain size";
            confirm(width == w ? L"visible frame at restored size" : L"visible frame after resize", true);
        };
        resizeAndConfirm(288, 176);
        resizeAndConfirm(w, h);
    } catch (const wchar_t* stage) {
        std::fwprintf(stderr, L"FAIL %ls | %ls | %ls\n", stage, render.error().c_str(), render.stats().c_str());
        return 1;
    }
    return 0;
}
