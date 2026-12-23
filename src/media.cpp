#include "media.hpp"

#include <windows.h>
#include <d3d11_4.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <emmintrin.h>

namespace fl {
using Microsoft::WRL::ComPtr;

namespace {
constexpr DWORD video = MF_SOURCE_READER_FIRST_VIDEO_STREAM;

struct Failure {
    const wchar_t* stage;
    HRESULT hr;
};
void check(HRESULT hr, const wchar_t* stage) {
    if (FAILED(hr)) throw Failure{stage, hr};
}
std::wstring describe(Failure e) {
    wchar_t code[32];
    swprintf(code, 32, L" (0x%08lX)", static_cast<unsigned long>(e.hr));
    return e.stage + std::wstring(code);
}

// RGB32 can be bottom-up. A 2D buffer provides the actual scanline, pitch
// and allocation bounds, even for padded D3D surfaces. Lock for reading only.
struct Pixels {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMF2DBuffer2> twoD;
    BYTE *row = nullptr, *base = nullptr;
    DWORD bytes = 0;
    LONG pitch = 0;
    bool locked = false;
    void map(IMFSample* sample, LONG defaultStride, int height) {
        DWORD count = 0;
        check(sample->GetBufferCount(&count), L"Video buffer count");
        check(count == 1 ? sample->GetBufferByIndex(0, &buffer)
                         : sample->ConvertToContiguousBuffer(&buffer), L"Video buffer");
        if (SUCCEEDED(buffer.As(&twoD))) {
            check(twoD->Lock2DSize(MF2DBuffer_LockFlags_Read, &row, &pitch, &base, &bytes),
                  L"Read decoded surface");
            locked = true;
        } else {
            check(buffer->Lock(&base, nullptr, &bytes), L"Read decoded pixels");
            locked = true;
            pitch = defaultStride;
            auto offset = pitch < 0 ? -int64_t(pitch) * (height - 1) : 0;
            if (offset >= bytes) throw Failure{L"Missing video data", E_INVALIDARG};
            row = base + offset;
        }
        if (!base || !row || !bytes) throw Failure{L"Empty video frame", E_INVALIDARG};
    }
    ~Pixels() {
        if (locked) {
            if (twoD) twoD->Unlock2D();
            else buffer->Unlock();
        }
    }
};
}

struct Decoder::Impl {
    ComPtr<IMFDXGIDeviceManager> manager;
    ComPtr<IMFSourceReader> reader;
    std::wstring path, lastError;
    bool ended = false, dxgiOutput = false;
    long long duration = 0, firstPts = 0, lastUs = -1;
    UINT32 width = 0, height = 0;
    UINT32 cropX = 0, cropY = 0, visibleWidth = 0, visibleHeight = 0;
    LONG stride = 0;

    void enableDxgi(IMFAttributes* attrs) {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        constexpr UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr,
              0, D3D11_SDK_VERSION, &device, nullptr, &context), L"Video device");
        ComPtr<ID3D11Multithread> threading;
        check(context.As(&threading), L"Video context");
        threading->SetMultithreadProtected(TRUE);
        UINT token = 0;
        check(MFCreateDXGIDeviceManager(&token, &manager), L"DXGI manager");
        check(manager->ResetDevice(device.Get(), token), L"DXGI video device");
        check(attrs->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, manager.Get()), L"Source device");
        check(attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE), L"Enable video MFT");
        check(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE),
              L"Enable video processor");
    }

    void format() {
        ComPtr<IMFMediaType> type;
        check(reader->GetCurrentMediaType(video, &type), L"Video stream format");
        GUID subtype{};
        check(type->GetGUID(MF_MT_SUBTYPE, &subtype), L"Video subtype");
        check(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height), L"Frame size");
        if (subtype != MFVideoFormat_RGB32 || !width || !height ||
            width > 8192 || height > 8192 || uint64_t(width)*height > 16777216)
            throw Failure{L"Unsupported video dimensions or pixel format", MF_E_INVALIDMEDIATYPE};
        UINT32 pitch;
        if (SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &pitch))) stride = LONG(pitch);
        else stride = -LONG(width * 4);

        // H.264 software decoding can produce macroblock-aligned storage
        // (for example 1920x1088 for a 1920x1080 video). Never display/cache
        // the uninitialized padding rows on the right or bottom.
        cropX = cropY = 0;
        visibleWidth = width;
        visibleHeight = height;
        MFVideoArea area{};
        for (auto key : {MF_MT_MINIMUM_DISPLAY_APERTURE, MF_MT_GEOMETRIC_APERTURE}) {
            if (FAILED(type->GetBlob(key, reinterpret_cast<BYTE*>(&area), sizeof(area), nullptr))) continue;
            if (area.OffsetX.value < 0 || area.OffsetY.value < 0 || area.Area.cx < 1 || area.Area.cy < 1 ||
                UINT32(area.OffsetX.value) + UINT32(area.Area.cx) > width ||
                UINT32(area.OffsetY.value) + UINT32(area.Area.cy) > height) continue;
            cropX = area.OffsetX.value;
            cropY = area.OffsetY.value;
            visibleWidth = area.Area.cx;
            visibleHeight = area.Area.cy;
            break;
        }
    }

    void init(bool hardware) {
        reader.Reset();
        manager.Reset();
        dxgiOutput = ended = false;
        duration = firstPts = 0;
        lastUs = -1;
        ComPtr<IMFAttributes> attrs;
        check(MFCreateAttributes(&attrs, 4), L"Video attributes");
        if (hardware) enableDxgi(attrs.Get());
        else {
            check(attrs->SetUINT32(MF_SOURCE_READER_DISABLE_DXVA, TRUE), L"Disable DXVA");
            check(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE),
                  L"Software video conversion");
        }
        check(MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), &reader), L"Open video");
        check(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), L"Deselect streams");
        check(reader->SetStreamSelection(video, TRUE), L"Find video stream");
        ComPtr<IMFMediaType> target;
        check(MFCreateMediaType(&target), L"Create video format");
        check(target->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), L"Video type");
        check(target->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32), L"Pixel format");
        check(reader->SetCurrentMediaType(video, nullptr, target.Get()), L"Negotiate RGB32");
        format();
        PROPVARIANT v{};
        if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,
                MF_PD_DURATION, &v)) && v.vt == VT_UI8) duration = v.uhVal.QuadPart / 10;
        PropVariantClear(&v);
    }

    void unpack(IMFSample* sample, Frame& out) {
        Pixels p;
        p.map(sample, stride, int(height));
        if (lastUs < 0 && manager) {
            ComPtr<IMFDXGIBuffer> dxgi;
            dxgiOutput = SUCCEEDED(p.buffer.As(&dxgi));
        }
        const auto rowBytes = int64_t(width) * 4;
        const auto start = int64_t(uintptr_t(p.row)) - int64_t(uintptr_t(p.base));
        const auto end = start + int64_t(height-1) * p.pitch;
        if (std::abs(int64_t(p.pitch)) < rowBytes || std::min(start,end) < 0 ||
            std::max(start,end) + rowBytes > p.bytes)
            throw Failure{L"Incomplete video frame", E_INVALIDARG};
        out.width = int(visibleWidth);
        out.height = int(visibleHeight);
        out.bgra.resize(size_t(visibleHeight)*visibleWidth*4);
        const auto mask = _mm_set1_epi32(int(0xff000000u));
        for (UINT32 y = 0; y < visibleHeight; ++y) {
            const BYTE* src = p.row + int64_t(y + cropY)*p.pitch + cropX*4;
            BYTE* dst = out.bgra.data() + size_t(y)*visibleWidth*4;
            // The fourth byte of RGB32 is undefined. Make pixels opaque
            // during the copy using SSE2, available on all Windows x64 CPUs.
            UINT32 x = 0;
            for (; x+4 <= visibleWidth; x+=4) {
                auto rgba = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x*4));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x*4), _mm_or_si128(rgba, mask));
            }
            for (; x < visibleWidth; ++x) {
                uint32_t pixel;
                std::memcpy(&pixel, src + x*4, 4);
                pixel |= 0xff000000u;
                std::memcpy(dst + x*4, &pixel, 4);
            }
        }
    }

    bool next(Frame& out) {
        if (ended) return false;
        for (unsigned empty = 0; empty < 256; ++empty) {
            DWORD flags = 0;
            LONGLONG pts = 0;
            ComPtr<IMFSample> sample;
            check(reader->ReadSample(video, 0, nullptr, &flags, &pts, &sample), L"Decode frame");
            if (flags & MF_SOURCE_READERF_ERROR) throw Failure{L"Video stream error", E_FAIL};
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) format();
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                ended = true;
                if (!sample) {
                    if (lastUs < 0) throw Failure{L"No video frames", MF_E_END_OF_STREAM};
                    return false;
                }
            }
            if (!sample) continue;
            unpack(sample.Get(), out);
            if (lastUs < 0) firstPts = pts;
            // Use presentation timestamps, not a guessed constant frame rate.
            const auto relative = pts > firstPts ? (uint64_t(pts)-uint64_t(firstPts))/10 : 0;
            out.timeUs = lastUs = std::max(lastUs, static_cast<long long>(relative));
            return true;
        }
        throw Failure{L"Too many empty video samples", E_FAIL};
    }
};

Decoder::Decoder() : impl_(std::make_unique<Impl>()) {}
Decoder::~Decoder() = default;
bool Decoder::open(const std::wstring& path, bool hardware) {
    auto& d = *impl_;
    d.reader.Reset();
    d.manager.Reset();
    d.lastError.clear();
    d.duration = 0;
    d.path = path;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        d.lastError = L"Video file unavailable";
        return false;
    }
    try {
        if (hardware) {
            try { d.init(true); return true; }
            catch (Failure) { /* Retry with CPU color conversion. */ }
        }
        d.init(false);
        return true;
    } catch (Failure e) { d.lastError = describe(e); }
    catch (...) { d.lastError = L"Video initialization failed"; }
    d.reader.Reset();
    return false;
}
bool Decoder::read(Frame& out) {
    auto& d = *impl_;
    if (!d.reader || !d.lastError.empty()) return false;
    try {
        try { return d.next(out); }
        catch (Failure) {
            // Some drivers only fail on the first ReadSample or texture map.
            // Never rewind the intro for a mid-stream decode error.
            if (!d.manager || d.lastUs >= 0) throw;
            d.init(false);
            return d.next(out);
        }
    } catch (Failure e) { d.lastError = describe(e); }
    catch (...) { d.lastError = L"Video frame decode failed"; }
    return false;
}
std::wstring Decoder::error() const { return impl_->lastError; }
long long Decoder::durationUs() const { return impl_->duration; }
std::wstring Decoder::backend() const {
    if (!impl_->reader) return L"MF (closed)";
    if (!impl_->manager) return L"MF software RGB32";
    return impl_->dxgiOutput ? L"MF D3D11 (DXGI surface)" : L"MF D3D11 requested";
}

} // namespace fl
