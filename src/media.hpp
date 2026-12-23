#pragma once
#include <memory>
#include <string>
#include <vector>

namespace fl {
struct Frame {
    int width = 0;
    int height = 0;
    long long timeUs = 0; // relative to the first decoded video frame
    std::vector<unsigned char> bgra; // top-down, tightly packed, opaque
};

// Construct and use on a single COM-initialized thread with MF started.
class Decoder {
public:
    Decoder();
    ~Decoder();
    bool open(const std::wstring& path, bool hardware);
    // Returns false on either EOF (empty error) or failure (nonempty error).
    bool read(Frame& out);
    std::wstring error() const;
    long long durationUs() const; // zero when unknown
    std::wstring backend() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Prepare while the desktop is being switched. No sound is played until
// start() releases the prefetched PCM using the video QPC time origin.
// The caller owns the MF lifetime and must outlive the sound worker.
class Sound {
public:
    Sound();
    ~Sound();
    void prepare(const std::wstring& path, int volume);
    bool ready() const; // prepared, intentionally silent, or setup failed
    void start(long long startUs);
    bool done() const;  // drained, intentionally silent, or failed
    bool ok() const;    // true only for successful completion or intentional silence
    void start(const std::wstring& path, int volume);
    void setVolume(int volume);
    void stop();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
