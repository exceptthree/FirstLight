#pragma once
#include <windows.h>
#include "media.hpp"

namespace fl {
// Fill a separate hidden layered HWND before showing it during D3D startup.
// This optional still never signals presentation to the host.
bool showPoster(HWND window, const Frame& frame, bool fill);
// Overlay the rendered video frame in a separate non-interactive window.
// On setup failure the original window is never hidden. Caller owns it.
bool fadeOut(HWND window, const Frame& last, bool fill, int milliseconds);
}
