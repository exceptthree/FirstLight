// Linked only into the isolated --test player. Exercise the same order as
// the failed login, without touching Windows' actual input desktop.
#include <windows.h>
#ifndef FIRSTLIGHT_RENDER_TESTS
#error Test hooks must never be linked into a shipping binary.
#endif

namespace fl::test {
bool inactive() {
    static const ULONGLONG started = GetTickCount64();
    return GetTickCount64() - started < 1100;
}
HRESULT presentOverride() {
    static unsigned attempts = 0;
    // Defer both the hidden prefill and the first visible attempt. All
    // later frames must go through the real swap chain and DWM.
    return ++attempts <= 2 ? DXGI_STATUS_OCCLUDED : S_OK;
}
}
