// Run from the project root on Windows x64 with MSYS2 MinGW64 on PATH:
// g++ -std=c++20 -O2 -static -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX tests/media_smoke.cpp src/media.cpp -lmfreadwrite -lmfplat -lmfuuid -ld3d11 -lole32 -luuid -o build/media_smoke.exe
// .\build\media_smoke.exe
// Decodes the bundled demo locally. No window, sound, cache, or Windows setting changes.
#include "../src/media.hpp"
#include <windows.h>
#include <mfapi.h>
#include <cstdio>

static bool decode(bool requestGpu) {
    fl::Decoder d;
    if (d.open(L"media\\nonexistent-test-clip.mp4", requestGpu) || d.error().empty()) return false;
    if (!d.open(L"media\\FirstLight.mp4", requestGpu)) {
        wprintf(L"Open failed: %ls\n", d.error().c_str());
        return false;
    }
    long long last = -1;
    size_t frames = 0;
    bool motion = false;
    fl::Frame f;
    std::vector<unsigned char> first;
    while (d.read(f)) {
        // 1000 visible lines, even if the decoder allocates 1008.
        if (f.width != 1600 || f.height != 1000 || f.bgra.size() != 1600*1000*4 ||
            (frames == 0 && f.timeUs != 0) || f.timeUs <= last) return false;
        if (frames++ == 0) first = f.bgra;
        for (size_t i=0; i<f.bgra.size(); i+=4096) {
            if (f.bgra[i+3] != 255) return false;
            motion |= f.bgra[i] != first[i];
        }
        last = f.timeUs;
    }
    wprintf(L"[%ls] %zu frames, %dx%d, last=%lld us, duration=%lld us, error=%ls\n",
        d.backend().c_str(), frames, f.width, f.height, last, d.durationUs(), d.error().c_str());
    return frames == 156 && motion && last >= 5166000 && last < 5168000 &&
           d.durationUs() >= 5200000 && d.durationUs() < 5250000 && d.error().empty();
}

int wmain() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    if (FAILED(MFStartup(MF_VERSION))) { CoUninitialize(); return 3; }
    bool gpu = decode(true);
    bool cpu = decode(false);
    MFShutdown();
    CoUninitialize();
    wprintf(L"Media smoke test: %ls\n", gpu && cpu ? L"PASS" : L"FAIL");
    return gpu && cpu ? 0 : 1;
}
