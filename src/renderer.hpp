#pragma once
#include <windows.h>
#include <memory>
#include <string>
#include "media.hpp"

namespace fl {
enum class Submission { Submitted, Occluded, Failed };
std::wstring inputDesktopState();
std::wstring displayState(HWND hwnd);
// One per ordinary, non-layered HWND. Use from the window's thread only.
class Renderer {
public:
    Renderer();
    ~Renderer();
    // Device only. Safe on an exclusive worker before init(); no HWND or Present.
    bool warmDevice(bool hardware);
    bool init(HWND hwnd, bool hardware, bool fill);
    // Rebind only if the actual client area changed, never on the basis
    // of an unverified display notification.
    bool syncSize(bool& resized);
    // A hidden surface can be temporarily unavailable during logon.
    Submission prefill(const Frame& f);
    // A true return authorizes the normal host path. On false the caller
    // must explicitly report a skip/failure, never FIRST_FRAME_PRESENTED.
    bool confirmFirst(const Frame& f, int timeoutMs);
    // After normal playback, verify the tail by a new presentation ID.
    bool confirmLast(const Frame& f, int timeoutMs);
    // For unverified previews and frames after the first confirmation.
    bool present(const Frame& f);
    std::wstring error() const;
    std::wstring stats() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
