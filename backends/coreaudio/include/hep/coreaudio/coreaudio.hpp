#pragma once

// CoreAudio HAL backend (macOS). Talks to one full-duplex AudioDevice through
// an IOProc: no AUHAL, no aggregate device, no resampling (spec §2.2).

#include "hep/audio/audio_callback.hpp"
#include "hep/audio/device.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace hep::coreaudio {

// Every device the HAL exposes, with the channel counts, rates, buffer range
// and declared latencies it really reports. Throws std::runtime_error.
std::vector<audio::DeviceInfo> enumerateDevices();

struct StreamStatus {
    std::uint64_t callbacks = 0;
    std::uint64_t overloads = 0;        // kAudioDeviceProcessorOverload notifications (≈ xrun)
    std::uint64_t oversizedBuffers = 0; // IOProc asked for more frames than preallocated: output silenced
    double maxCallbackUs = 0.0;         // worst wall time inside the IOProc since the last status()
    bool deviceAlive = true;            // false after unplug
    bool sampleRateChanged = false;     // someone changed the device rate while streaming
};

class HalStream {
public:
    // Opens config.device: sets and verifies the nominal sample rate and the
    // buffer size, checks the float32 HAL format and the channel counts.
    // Throws std::runtime_error. The callback must outlive the stream.
    HalStream(const audio::StreamConfig& config, audio::AudioCallback& callback);
    ~HalStream(); // stops, then restores the device's previous rate and buffer size
    HalStream(const HalStream&) = delete;
    HalStream& operator=(const HalStream&) = delete;
    HalStream(HalStream&&) = delete;
    HalStream& operator=(HalStream&&) = delete;

    void start(); // throws std::runtime_error
    void stop() noexcept;

    std::uint32_t bufferFrames() const noexcept; // as accepted by the device
    std::uint32_t maxFrames() const noexcept;    // largest block the callback can receive
    double sampleRate() const noexcept;
    StreamStatus status(); // resets maxCallbackUs

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hep::coreaudio
