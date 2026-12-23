#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fl {
struct ClipInfo {
    long long durationUs = 0;
    double fps = 0;
    int width = 0, height = 0;
    std::vector<unsigned char> bgra; // top-down, opaque, width * 4 bytes per row
};

namespace clip_detail {
using Microsoft::WRL::ComPtr;
constexpr DWORD stream = MF_SOURCE_READER_FIRST_VIDEO_STREAM;

struct Runtime {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool ready = SUCCEEDED(com) && SUCCEEDED(MFStartup(MF_VERSION));
    ~Runtime() {
        if (ready) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

struct Layout {
    UINT32 width = 0, height = 0, x = 0, y = 0;
    LONG stride = 0;

    bool read(IMFMediaType* type, ClipInfo& info) {
        if (FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &width, &height)) ||
            !width || !height || width > 8192 || height > 8192 ||
            uint64_t(width) * height > 16777216) return false;
        stride = LONG(MFGetAttributeUINT32(type, MF_MT_DEFAULT_STRIDE, UINT32(-LONG(width * 4))));
        info.width = int(width);
        info.height = int(height);
        x = y = 0;
        // H.264 may decode into a surface with padded bottom/right edges.
        for (auto key : {MF_MT_MINIMUM_DISPLAY_APERTURE, MF_MT_GEOMETRIC_APERTURE}) {
            MFVideoArea area{};
            if (FAILED(type->GetBlob(key, reinterpret_cast<BYTE*>(&area), sizeof area, nullptr))) continue;
            if (area.OffsetX.value < 0 || area.OffsetY.value < 0 ||
                area.Area.cx <= 0 || area.Area.cy <= 0 ||
                UINT32(area.OffsetX.value) + UINT32(area.Area.cx) > width ||
                UINT32(area.OffsetY.value) + UINT32(area.Area.cy) > height) continue;
            x = UINT32(area.OffsetX.value);
            y = UINT32(area.OffsetY.value);
            info.width = int(area.Area.cx);
            info.height = int(area.Area.cy);
            break;
        }
        return true;
    }
};

struct Pixels {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMF2DBuffer2> surface;
    bool locked = false;
    ~Pixels() {
        if (!locked) return;
        if (surface) surface->Unlock2D();
        else buffer->Unlock();
    }

    bool copy(IMFSample* sample, const Layout& layout, ClipInfo& info) {
        DWORD count = 0, bytes = 0;
        if (FAILED(sample->GetBufferCount(&count)) || !count ||
            FAILED(count == 1 ? sample->GetBufferByIndex(0, &buffer)
                              : sample->ConvertToContiguousBuffer(&buffer))) return false;
        BYTE *base = nullptr, *top = nullptr;
        LONG pitch = layout.stride;
        int64_t first = 0;
        if (SUCCEEDED(buffer.As(&surface))) {
            if (FAILED(surface->Lock2DSize(MF2DBuffer_LockFlags_Read, &top, &pitch, &base, &bytes))) return false;
            locked = true;
            if (!top || !base || uintptr_t(top) - uintptr_t(base) >= bytes) return false;
            first = int64_t(uintptr_t(top) - uintptr_t(base));
        } else {
            if (FAILED(buffer->Lock(&base, nullptr, &bytes))) return false;
            locked = true;
            if (!base) return false;
            if (pitch < 0) first = -int64_t(pitch) * (layout.height - 1);
        }
        const int64_t last = first + int64_t(pitch) * (layout.height - 1);
        const auto rowBytes = int64_t(layout.width) * 4;
        if ((pitch > -rowBytes && pitch < rowBytes) || last < 0 ||
            (std::max)(first, last) + rowBytes > bytes) return false;
        const size_t span = size_t(info.width) * 4;
        info.bgra.resize(span * info.height);
        for (int y = 0; y < info.height; ++y) {
            const auto offset = first + int64_t(y + layout.y) * pitch + int64_t(layout.x) * 4;
            BYTE* dest = info.bgra.data() + size_t(y) * span;
            std::memcpy(dest, base + offset, span);
            for (size_t x = 3; x < span; x += 4) dest[x] = 255;
        }
        return true;
    }
};
} // namespace clip_detail

// Run on a worker thread. The cover is independent of the verified startup
// image; it never replaces or writes the player's first-frame cache.
inline ClipInfo inspectClip(const std::wstring& path, bool needImage) try {
    using namespace clip_detail;
    if (path.size() < 4 || path[1] != L':' || path[2] != L'\\' ||
        path.find_first_of(L":\"\r\n", 2) != std::wstring::npos ||
        GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED) return {};
    const auto attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) return {};

    Runtime runtime;
    if (!runtime.ready) return {};
    ComPtr<IMFAttributes> attrs;
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> native;
    if (FAILED(MFCreateAttributes(&attrs, 2)) ||
        (needImage && (FAILED(attrs->SetUINT32(MF_SOURCE_READER_DISABLE_DXVA, TRUE)) ||
                       FAILED(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE)))) ||
        FAILED(MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), &reader)) ||
        FAILED(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE)) ||
        FAILED(reader->SetStreamSelection(stream, TRUE)) ||
        FAILED(reader->GetNativeMediaType(stream, 0, &native))) return {};
    ClipInfo info;
    Layout layout;
    if (!layout.read(native.Get(), info)) return {};
    UINT32 num = 0, den = 0;
    if (SUCCEEDED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &num, &den)) && den)
        info.fps = double(num) / den;
    PROPVARIANT duration{};
    if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,
                  MF_PD_DURATION, &duration)) && duration.vt == VT_UI8)
        info.durationUs = static_cast<long long>(duration.uhVal.QuadPart / 10);
    PropVariantClear(&duration);
    if (!needImage) return info;

    ComPtr<IMFMediaType> output;
    if (FAILED(MFCreateMediaType(&output)) ||
        FAILED(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
        FAILED(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
        FAILED(reader->SetCurrentMediaType(stream, nullptr, output.Get()))) return {};

    // MF seeks to a preceding keyframe. Decode forward, bounding the work
    // for unusually long GOPs, clips with no duration or non-seekable files.
    PROPVARIANT position{};
    position.vt = VT_I8;
    // 45% of the duration, converted from microseconds to 100 ns units.
    const LONGLONG goal = info.durationUs ? (info.durationUs / 2) * 9 : 5000000;
    position.hVal.QuadPart = goal;
    if (info.durationUs) reader->SetCurrentPosition(GUID_NULL, position);
    ComPtr<IMFSample> cover;
    const auto until = GetTickCount64() + 2500;
    for (unsigned i = 0; i < 240 && GetTickCount64() < until; ++i) {
        DWORD flags = 0;
        LONGLONG pts = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, &pts, &sample)) ||
            (flags & MF_SOURCE_READERF_ERROR)) return {};
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) cover.Reset();
        if (sample) {
            cover.Swap(sample);
            if (pts >= goal) break;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    ComPtr<IMFMediaType> actual;
    GUID subtype{};
    if (!cover || FAILED(reader->GetCurrentMediaType(stream, &actual)) ||
        FAILED(actual->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_RGB32 ||
        !layout.read(actual.Get(), info) || !Pixels{}.copy(cover.Get(), layout, info)) return {};
    return info;
} catch (...) {
    return {};
}
} // namespace fl
