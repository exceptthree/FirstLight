#include "fade.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <dwmapi.h>

namespace fl {
namespace {
constexpr wchar_t fadeClass[] = L"FirstLight.VideoFade";

struct Still {
    const Frame& frame;
    bool fill;
    bool painted = false;

    bool paint(HWND window, HDC dc) const {
        RECT box{};
        if (!dc || !GetClientRect(window, &box) || box.right <= 0 || box.bottom <= 0) return false;
        const double sx = double(box.right) / frame.width;
        const double sy = double(box.bottom) / frame.height;
        const double scale = fill ? std::max(sx, sy) : std::min(sx, sy);
        const int w = std::max(1L, std::lround(scale * frame.width));
        const int h = std::max(1L, std::lround(scale * frame.height));
        if (!fill) FillRect(dc, &box, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        BITMAPINFO bmp{};
        bmp.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmp.bmiHeader.biWidth = frame.width;
        bmp.bmiHeader.biHeight = -frame.height;
        bmp.bmiHeader.biPlanes = 1;
        bmp.bmiHeader.biBitCount = 32;
        bmp.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        const int lines = StretchDIBits(dc, (box.right-w)/2, (box.bottom-h)/2, w, h,
            0, 0, frame.width, frame.height, frame.bgra.data(), &bmp, DIB_RGB_COLORS, SRCCOPY);
        return lines != 0 && lines != int(GDI_ERROR);
    }
};

LRESULT CALLBACK fadeWindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_PAINT: {
        auto* still = reinterpret_cast<Still*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        if (still) still->painted = still->paint(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, message, w, l);
}

struct Overlay {
    HWND h;
    ~Overlay() { if (h) DestroyWindow(h); }
};
}

bool showPoster(HWND window, const Frame& frame, bool fill) {
    RECT box{};
    if (!GetWindowRect(window, &box) || frame.width <= 0 || frame.height <= 0
        || frame.bgra.size() != size_t(frame.width) * frame.height * 4) return false;
    POINT pos{box.left, box.top}, origin{};
    SIZE size{box.right-box.left, box.bottom-box.top};
    if (size.cx <= 0 || size.cy <= 0 || size_t(size.cx)*size.cy > 33554432) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size.cx;
    info.bmiHeader.biHeight = -size.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    void* pixels = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HGDIOBJ old = bmp ? SelectObject(dc, bmp) : nullptr;
    // Push the complete opaque image in one operation. No GDI calls touch
    // the flip-model playback HWND and no desktop pixels are read.
    const bool ready = old && Still{frame,fill}.paint(window, dc) && GdiFlush()
        && UpdateLayeredWindow(window, nullptr, &pos, &size, dc, &origin, 0, nullptr, ULW_OPAQUE);
    if (old) SelectObject(dc, old);
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    return ready && SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
}

bool fadeOut(HWND window, const Frame& last, bool fill, int milliseconds) {
    if (milliseconds <= 0 || !IsWindowVisible(window) || IsIconic(window)
        || last.width <= 0 || last.height <= 0 || last.width > 16384 || last.height > 16384
        || last.bgra.size() != size_t(last.width) * last.height * 4) return false;
    RECT bounds{};
    POINT topLeft{0, 0};
    if (!GetClientRect(window, &bounds) || !ClientToScreen(window, &topLeft)
        || bounds.right <= 0 || bounds.bottom <= 0) return false;

    WNDCLASSW wc{};
    wc.lpfnWndProc = fadeWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = fadeClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    Still still{last, fill};
    constexpr DWORD style = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE
                          | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
    Overlay overlay{CreateWindowExW(style, fadeClass, L"", WS_POPUP, topLeft.x, topLeft.y,
        bounds.right, bounds.bottom, nullptr, nullptr, wc.hInstance, &still)};
    HWND fade = overlay.h;
    if (!fade || !SetLayeredWindowAttributes(fade, 0, 255, LWA_ALPHA)
        || !SetWindowPos(fade, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW)
        || !RedrawWindow(fade, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW)
        || !still.painted || !GdiFlush() || FAILED(DwmFlush())) return false;

    // The D3D surface is untouched until its opaque replacement is ready.
    // The compositor now updates just the uniform alpha, not a 4K bitmap.
    ShowWindow(window, SW_HIDE);
    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    const auto duration = std::chrono::milliseconds(std::min(milliseconds, 5000));
    while (Clock::now() - begin < duration) {
        MSG msg{};
        for (int i = 0; i < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(msg.wParam));
                return true;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const double t = std::min(1.0, std::chrono::duration<double,std::milli>(Clock::now()-begin).count()
                                             / duration.count());
        const auto opacity = static_cast<BYTE>(std::lround(255.0 * (1.0 - t*t*(3.0 - 2.0*t))));
        if (!SetLayeredWindowAttributes(fade, 0, opacity, LWA_ALPHA)) break;
        MsgWaitForMultipleObjectsEx(0, nullptr, 8, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return true;
}
}
