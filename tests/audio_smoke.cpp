// Build only alongside the silent test variant of audio.cpp.
#ifndef FIRSTLIGHT_AUDIO_SILENT_TEST
#error Run tests/audio.ps1 to compile the silent WASAPI test
#endif
#include "../src/media.hpp"
#include "../src/common.hpp"
#include <mfapi.h>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    if (FAILED(MFStartup(MF_VERSION))) { CoUninitialize(); return 3; }
    {
        fl::Sound sound;
        auto waitFor = [](auto predicate, unsigned budget) {
            const auto deadline = GetTickCount64() + budget;
            while (!predicate() && GetTickCount64() < deadline) Sleep(5);
            return predicate();
        };
        auto ready = [&]{ return sound.ready(); };
        auto done = [&]{ return sound.done(); };
        if (!ready() || !done() || !sound.ok()) return 4;
        fl::setLogName(L"muted.log");
        sound.start(argv[1], 0);
        if (!ready() || !done() || !sound.ok()) return 5;
        sound.stop();

        fl::setLogName(L"missing.log");
        sound.start(fl::here() + L"\\missing.mp4", 25);
        if (!waitFor(done, 4000) || !ready() || sound.ok()) return 6;
        sound.stop();

        fl::setLogName(L"cancelled.log");
        sound.prepare(argv[1], 25);
        if (!waitFor(ready, 4000) || sound.done()) return 7;
        const auto stopping = GetTickCount64();
        sound.stop();
        if (GetTickCount64() - stopping > 1000 || !done() || sound.ok()) return 8;

        fl::setLogName(L"audio.log");
        sound.prepare(argv[1], 25);
        if (!waitFor(ready, 4000) || done()) return 9;
        Sleep(750); // Simulate an inactive desktop. No audio may start yet.
        if (done()) return 10;
        fl::log(L"VIDEO_RELEASE");
        sound.start(fl::nowUs());
        if (!waitFor(done, 16000) || !sound.ok()) return 11;
        sound.stop();
    }
    MFShutdown();
    CoUninitialize();
    return 0;
}
