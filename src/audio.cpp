#include "media.hpp"
#include "common.hpp"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwchar>
#include <mutex>
#include <thread>

namespace fl {
using Microsoft::WRL::ComPtr;

namespace {
constexpr DWORD audio = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
using Clock = std::chrono::steady_clock;
using std::to_wstring;
struct Failure {
    const wchar_t* stage;
    HRESULT hr;
    std::wstring describe() const {
        wchar_t value[16]{};
        std::swprintf(value, 16, L"0x%08lX", static_cast<unsigned long>(hr));
        return std::wstring(L"stage=") + stage + L" hr=" + value;
    }
    bool transient() const {
        return hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == AUDCLNT_E_SERVICE_NOT_RUNNING ||
               hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_RESOURCES_INVALIDATED ||
               hr == AUDCLNT_E_DEVICE_IN_USE || hr == HRESULT_FROM_WIN32(ERROR_NOT_READY);
    }
};
void check(HRESULT hr, const wchar_t* stage) {
    if (FAILED(hr)) throw Failure{stage, hr};
}
struct Progress {
    unsigned long long decoded = 0, frames = 0, packets = 0;
    bool started = false, noStream = false;
#ifdef FIRSTLIGHT_AUDIO_SILENT_TEST
    int peak = 0;
#endif
};
struct Format {
    WAVEFORMATEX* value = nullptr;
    ~Format() { CoTaskMemFree(value); }
};
struct Samples {
    ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    DWORD size = 0;
    ~Samples() { if (data) buffer->Unlock(); }
};
}

struct Sound::Impl {
    enum class State { Preparing, Primed, Complete, Failed };
    std::atomic<State> state{State::Complete};
    std::thread worker;
    std::atomic<bool> cancel{false};
    std::atomic<int> volume{0};
    std::mutex gate;
    std::condition_variable wake;
    long long startUs = 0;

    // Wait on a closed gate, never a running stream. A long lock can
    // invalidate the endpoint. Check the queue occasionally so the outer
    // retry can reopen from sample zero, but never rewind a running stream.
    bool release(IAudioClient* client, long long offsetUs, Progress& progress, const WAVEFORMATEX& wf) {
        log(L"AUDIO_PRIMED frames=" + to_wstring(progress.frames) + L" offsetUs=" + to_wstring(offsetUs));
        state = State::Primed;
        std::unique_lock lock(gate);
        while (!wake.wait_for(lock, std::chrono::milliseconds(250), [&]{ return cancel || startUs; })) {
            lock.unlock();
            UINT32 left = 0;
            check(client->GetCurrentPadding(&left), L"preflight");
            if (!left) throw Failure{L"lost-preroll", AUDCLNT_E_RESOURCES_INVALIDATED};
            lock.lock();
        }
        const auto target = startUs + offsetUs;
        const auto delay = target - nowUs();
        if (delay > 0) wake.wait_for(lock, std::chrono::microseconds(delay), [&]{ return cancel.load(); });
        if (cancel) return false;
        lock.unlock();
        check(client->Start(), L"start");
        progress.started = true;
        log(L"AUDIO_STARTED volume=" + to_wstring(volume.load()) + L" sampleRate=" + to_wstring(wf.nSamplesPerSec) +
            L" channels=" + to_wstring(wf.nChannels) + L" bits=" + to_wstring(wf.wBitsPerSample) +
            L" startDeltaUs=" + to_wstring(nowUs() - target));
        return true;
    }

    // Decode just the audio stream; a missing codec or device must never
    // stop the video, and we never modify endpoint/session master volume.
    void play(const std::wstring& path, Progress& progress) {
        ComPtr<IMFSourceReader> reader;
        ComPtr<IMFMediaType> type, negotiated;
        check(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader), L"open");
        check(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), L"deselect");
        const HRESULT select = reader->SetStreamSelection(audio, TRUE);
        if (select == MF_E_INVALIDSTREAMNUMBER) {
            progress.noStream = true;
            log(L"AUDIO_NO_STREAM");
            return;
        }
        check(select, L"audio-stream");
        check(MFCreateMediaType(&type), L"format");
        check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio), L"audio-type");
        check(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM), L"pcm-type");
        check(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16), L"pcm-depth");
        check(reader->SetCurrentMediaType(audio, nullptr, type.Get()), L"negotiate-pcm");
        check(reader->GetCurrentMediaType(audio, &negotiated), L"read-format");
        if (cancel) return;
        Format format;
        UINT32 size = 0;
        check(MFCreateWaveFormatExFromMFMediaType(negotiated.Get(), &format.value, &size, 0), L"wave-format");
        if (!format.value || size < sizeof(WAVEFORMATEX)) throw Failure{L"wave-format", MF_E_INVALIDMEDIATYPE};
        const WAVEFORMATEX& wf = *format.value;
        if (wf.wBitsPerSample != 16 || wf.nChannels < 1 || wf.nChannels > 8 ||
            wf.nBlockAlign != wf.nChannels * 2 || wf.nSamplesPerSec < 8000 || wf.nSamplesPerSec > 192000)
            throw Failure{L"validate-pcm", MF_E_INVALIDMEDIATYPE};

        ComPtr<IAudioClient> client;
        ComPtr<IAudioRenderClient> render;
        UINT32 capacity = 0;
        // Shared mode lets Windows mix the clip with normal desktop sounds.
        constexpr DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | AUDCLNT_STREAMFLAGS_NOPERSIST;
        // The default endpoint may appear shortly after sign-in. Only retry
        // device setup, on this worker, before any samples have been consumed.
        const auto retryUntil = Clock::now() + std::chrono::milliseconds(2400);
        for (int attempt = 1; !cancel; ++attempt) {
            try {
                ComPtr<IMMDeviceEnumerator> devices;
                ComPtr<IMMDevice> endpoint;
                check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&devices)), L"enumerator");
                check(devices->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint), L"endpoint");
                check(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                                         reinterpret_cast<void**>(client.GetAddressOf())), L"activate");
                check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 600000, 0, &wf, nullptr), L"initialize");
                check(client->GetBufferSize(&capacity), L"capacity");
                if (!capacity) throw Failure{L"capacity", E_UNEXPECTED};
                check(client->GetService(IID_PPV_ARGS(&render)), L"render-service");
                break;
            } catch (const Failure& error) {
                if (!error.transient() || Clock::now() >= retryUntil) throw;
                render.Reset();
                client.Reset();
                log(L"AUDIO_RETRY " + error.describe() + L" attempt=" + to_wstring(attempt));
                for (int n = 0; n < 10 && !cancel; ++n) Sleep(10);
                if (Clock::now() >= retryUntil) throw;
            }
        }

        unsigned empty = 0;
        long long offsetUs = 0;
        while (!cancel) {
            ComPtr<IMFSample> sample;
            LONGLONG pts = 0;
            DWORD status = 0;
            check(reader->ReadSample(audio, 0, nullptr, &status, &pts, &sample), L"read-pcm");
            if (status & MF_SOURCE_READERF_ERROR) throw Failure{L"reader-error", E_FAIL};
            if (status & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
                throw Failure{L"format-changed", MF_E_INVALIDMEDIATYPE};
            if (!sample) {
                if (status & MF_SOURCE_READERF_ENDOFSTREAM) break;
                if (++empty > 256) throw Failure{L"empty-samples", E_FAIL};
                continue;
            }
            empty = 0;
            Samples pcm;
            check(sample->ConvertToContiguousBuffer(&pcm.buffer), L"sample-buffer");
            check(pcm.buffer->Lock(&pcm.data, nullptr, &pcm.size), L"lock-pcm");
            if (pcm.size % wf.nBlockAlign) throw Failure{L"unaligned-pcm", MF_E_INVALIDMEDIATYPE};
            const UINT32 frames = pcm.size / wf.nBlockAlign;
            progress.decoded += frames;
            UINT32 pos = 0;
            // Preserve intentional lead-in silence without skipping samples
            // because of how long it took to open the decoder or endpoint.
            if (!progress.frames) offsetUs = std::max(0LL, pts/10);
            while (pos < frames && !cancel) {
                UINT32 filled = 0;
                check(client->GetCurrentPadding(&filled), L"padding");
                if (filled >= capacity) { Sleep(4); continue; }
                const UINT32 count = std::min(frames-pos, capacity-filled);
                BYTE* dest = nullptr;
                check(render->GetBuffer(count, &dest), L"get-buffer");
                const int gain = volume.load();
                auto* source = reinterpret_cast<const short*>(pcm.data) + size_t(pos)*wf.nChannels;
                auto* output = reinterpret_cast<short*>(dest);
                DWORD packetFlags = 0;
#ifdef FIRSTLIGHT_AUDIO_SILENT_TEST
                packetFlags = AUDCLNT_BUFFERFLAGS_SILENT;
#endif
                for (size_t n = 0; n < size_t(count)*wf.nChannels; ++n) {
                    const auto value = static_cast<short>(int(source[n]) * gain / 100);
#ifdef FIRSTLIGHT_AUDIO_SILENT_TEST
                    progress.peak = std::max(progress.peak, std::abs(int(value)));
                    output[n] = 0;
#else
                    output[n] = value;
#endif
                }
                check(render->ReleaseBuffer(count, packetFlags), L"release-buffer");
                ++progress.packets;
                progress.frames += count;
                pos += count;
                if (!progress.started && filled + count == capacity &&
                    !release(client.Get(), offsetUs, progress, wf)) return;
            }
            if (status & MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
        // A very short clip can reach EOF before the queue reaches capacity.
        if (!cancel && !progress.started && progress.frames &&
            !release(client.Get(), offsetUs, progress, wf)) return;
        if (progress.started) {
            const auto drainBy = Clock::now() + std::chrono::milliseconds(750);
            while (!cancel) {
                UINT32 left = 0;
                check(client->GetCurrentPadding(&left), L"drain");
                if (!left) break;
                if (Clock::now() >= drainBy) throw Failure{L"drain", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
                Sleep(3);
            }
            check(client->Stop(), L"stop");
            if (!cancel) log(L"AUDIO_DRAINED queuedFrames=0");
        } else if (!cancel) throw Failure{L"no-playable-pcm", MF_E_END_OF_STREAM};
    }
};

Sound::Sound() : impl_(std::make_unique<Impl>()) {}
Sound::~Sound() { stop(); }
void Sound::start(const std::wstring& path, int volume) {
    prepare(path, volume);
    start(nowUs());
}
bool Sound::ready() const { return impl_->state != Impl::State::Preparing; }
bool Sound::done() const {
    const auto status = impl_->state.load();
    return status == Impl::State::Complete || status == Impl::State::Failed;
}
bool Sound::ok() const { return impl_->state == Impl::State::Complete; }
void Sound::start(long long startUs) {
    {
        std::lock_guard lock(impl_->gate);
        if (impl_->cancel || impl_->startUs) return;
        impl_->startUs = startUs > 0 ? startUs : nowUs();
    }
    impl_->wake.notify_all();
}
void Sound::prepare(const std::wstring& path, int volume) {
    stop();
    if (volume <= 0) {
        impl_->state = Impl::State::Complete;
        log(L"AUDIO_MUTED volume=0"); return;
    }
    setVolume(volume);
    impl_->state = Impl::State::Preparing;
    impl_->startUs = 0;
    impl_->cancel = false;
    try {
        impl_->worker = std::thread([impl=impl_.get(), path] {
            Progress progress;
            HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const wchar_t* outcome = L"error";
            bool completed = false;
            try {
                check(com, L"com");
                for (int retry = 0; ; ++retry) {
                    try {
                        impl->play(path, progress);
                        break;
                    } catch (const Failure& error) {
                        if (progress.started || !progress.frames || !error.transient() ||
                            impl->cancel || retry >= 2) throw;
                        impl->state = Impl::State::Preparing;
                        log(L"AUDIO_REPRIME " + error.describe());
                        progress = {};
                    }
                }
                completed = !impl->cancel;
                outcome = !completed ? L"cancelled" : progress.noStream ? L"no-stream" : L"complete";
            } catch (const Failure& error) {
                log((progress.started ? L"AUDIO_ERROR " : L"AUDIO_UNAVAILABLE ") + error.describe());
            } catch (...) {
                log(L"AUDIO_UNAVAILABLE stage=worker hr=0x80004005");
            }
            if (SUCCEEDED(com)) CoUninitialize();
            auto summary = L"AUDIO_END packets=" + to_wstring(progress.packets) + L" frames=" +
                to_wstring(progress.frames) + L" decodedFrames=" + to_wstring(progress.decoded) + L" result=" + outcome;
#ifdef FIRSTLIGHT_AUDIO_SILENT_TEST
            summary += L" silent=1 peak=" + to_wstring(progress.peak);
#endif
            log(summary);
            impl->state = completed ? Impl::State::Complete : Impl::State::Failed;
        });
    } catch (...) {
        impl_->state = Impl::State::Failed;
        log(L"AUDIO_UNAVAILABLE stage=thread hr=0x80004005");
    }
}
void Sound::setVolume(int volume) { impl_->volume = std::clamp(volume, 0, 100); }
void Sound::stop() {
    {
        std::lock_guard lock(impl_->gate);
        impl_->cancel = true;
    }
    impl_->wake.notify_all();
    if (impl_->worker.joinable()) impl_->worker.join();
}
} // namespace fl
