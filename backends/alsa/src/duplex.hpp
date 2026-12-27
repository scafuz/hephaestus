#pragma once

// The ALSA backend's audio loop, independent of ALSA itself so it is tested
// everywhere with a fake PCM (tests/unit/test_alsa_duplex.cpp):
//   read one period from capture → planar floats → the engine → driver samples
//   → write one period to playback.
// Blocking read/write on hw: devices, interleaved frames, playback kept
// `periods` periods ahead of capture (the round trip is capture period +
// playback queue). Xruns are counted and recovered; a lost device ends the loop.

#include "hep/audio/audio_system.hpp"
#include "hep/audio/sample_format.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace hep::alsa {

// Recoveries without one good period in between before the stream is given up:
// a device that xruns at once after every restart would otherwise keep a
// SCHED_FIFO thread spinning.
inline constexpr std::uint32_t kMaxRecoveriesInARow = 50;

// What ALSA calls return, as the loop needs it: frames moved, or a negative errno
// (-EPIPE xrun, -ESTRPIPE suspended, -EINTR/-EAGAIN try again, anything else fatal,
// including a timeout the adapter reports when the device clock stops).
class Pcm {
public:
    Pcm() = default;
    virtual ~Pcm() = default;
    Pcm(const Pcm&) = delete;
    Pcm& operator=(const Pcm&) = delete;

    virtual long read(void* interleaved, std::uint32_t frames) noexcept = 0;
    virtual long write(const void* interleaved, std::uint32_t frames) noexcept = 0;
    virtual int prepare() noexcept = 0;
    virtual int start() noexcept = 0;
    virtual int drop() noexcept = 0;
    // Start and stop together with `other` (same card, same clock); < 0 when not possible.
    virtual int link(Pcm& other) noexcept = 0;
    virtual int unlink() noexcept = 0;
    // After a suspend (-ESTRPIPE); -EAGAIN while the hardware is not ready yet.
    virtual int resume() noexcept = 0;
};

struct PcmFormat {
    std::uint32_t channels = 0;
    audio::SampleFormat format = audio::SampleFormat::Int32;
    std::uint32_t periodFrames = 0;
    std::uint32_t periods = 2; // playback queue, in periods
};

class Duplex {
public:
    // capture may be null (outputs only). Both formats must have the same period.
    Duplex(Pcm* capture, PcmFormat captureFormat, Pcm& playback, PcmFormat playbackFormat,
           audio::AudioCallback& callback);

    // Allocates, prepares, links, queues silence and starts; again after stop().
    // Returns an error text, empty on success.
    std::string start();
    // One period. False when the stream cannot go on (device lost).
    bool runPeriod() noexcept;
    void stop() noexcept;
    // Any thread. Resets maxCallbackUs.
    audio::StreamStatus status();

private:
    bool transfer(bool reading) noexcept;
    bool queueSilence() noexcept;
    bool restart() noexcept;
    bool recoverOrFail(long error) noexcept;
    void resumeAfterSuspend() noexcept;

    Pcm* capture_;
    PcmFormat captureFormat_;
    Pcm& playback_;
    PcmFormat playbackFormat_;
    audio::AudioCallback& callback_;
    bool linked_ = false;
    std::uint32_t recoveriesInARow_ = 0;

    std::vector<std::uint8_t> captureBytes_;
    std::vector<std::uint8_t> playbackBytes_;
    std::vector<float> inputs_;
    std::vector<float> outputs_;
    std::vector<const float*> inputPtrs_;
    std::vector<float*> outputPtrs_;

    std::atomic<std::uint64_t> callbacks_{0};
    std::atomic<std::uint64_t> overloads_{0};
    std::atomic<std::uint64_t> maxCallbackNs_{0};
    std::atomic<bool> alive_{true};
};

} // namespace hep::alsa
