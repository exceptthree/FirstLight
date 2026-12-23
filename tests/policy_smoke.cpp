#include "../src/control.hpp"
#include <filesystem>
#include <iostream>

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    namespace fs = std::filesystem;
    const fs::path bin(fl::here()), root = bin.parent_path();
    // Even if copied into the production bin, never load or write its userdata.
    if (bin.filename() != L"bin" || root.parent_path().filename() != L"build" ||
        !root.filename().wstring().starts_with(L"policy-") || argc < 2) return 2;

    const std::wstring action = argv[1];
    auto cfg = fl::load();
    if (cfg.video != (root / L"media" / L"FirstLight.mp4").wstring()) return 3;
    constexpr auto login = L"login-approved", preview = L"preview-ok";
    if (action == L"seed") {
        // Test both waiting limits without locking the workstation.
        fl::DesktopSwitchWait normal,locked;
        normal.update(1000,false);
        normal.update(15500,false);
        if(normal.until!=21000)return 11;
        locked.update(1000,true);
        for(long long t=2000;t<=302000;t+=1000)locked.update(t,true);
        if(locked.until!=301000)return 12;
        fl::DesktopSwitchWait expired;
        expired.update(1000,false);expired.update(23000,true);
        if(expired.until!=21000)return 13;
        std::wcout << L"PASS switch deadline, lock cap and no extension after expiry\n";
        if (cfg.compatible || fl::tested(login, cfg) || fl::tested(preview, cfg)) return 4;
        return fl::save(cfg) && fl::tested(preview, cfg, true) ? 0 : 5;
    }
    if (argc < 3) return 2;
    const std::wstring mode = argv[2];
    if (mode != L"strict" && mode != L"compatible") return 2;
    const bool compatible = mode == L"compatible";
    if (action == L"save") {
        cfg.compatible = compatible;
        return fl::save(cfg) ? 0 : 6;
    }
    if (cfg.compatible != compatible) return 7;
    if (!fl::tested(preview, cfg)) return 8;
    if (action == L"approve") return fl::tested(login, cfg, true) ? 0 : 9;
    if (action != L"check" || argc != 4) return 2;
    const std::wstring expected = argv[3];
    if (expected != L"approved" && expected != L"denied") return 2;
    if (fl::tested(login, cfg) != (expected == L"approved")) return 10;
    std::wcout << L"PASS " << mode << L" login " << expected << L", preview valid\n";
    return 0;
}
