// Emulate a desktop that stays inactive until the host has acknowledged
// a mock compatibility handoff. No Windows session or input changes.
#include "../src/control.hpp"
#if !defined(FIRSTLIGHT_RENDER_TESTS) || !defined(FIRSTLIGHT_SESSION_TEST)
#error For the isolated simulation only
#endif
namespace fl::test {
bool inactive() {
    static Channel events;
    static const bool connected=__argc==4 && events.connect(__wargv[2]);
    if(!connected||!events.got(CompatStarted))return true;
    static const auto transition=GetTickCount64();
    // Replay Explorer-to-switch intervals from the user's trace. Maintain
    // real video rendering and real timeouts in all three processes.
    static const ULONGLONG delay=flag(L"slow-shell")?18070:4420;
    if(events.got(ShellObserved)&&flag(L"stall-player"))Sleep(6500);
    return GetTickCount64()-transition<delay;
}
HRESULT presentOverride(){return S_OK;}
}
