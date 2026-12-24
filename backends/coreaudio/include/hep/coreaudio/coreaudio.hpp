#pragma once

// CoreAudio HAL backend (macOS). Talks to one full-duplex AudioDevice through
// an IOProc: no AUHAL, no aggregate device, no resampling (spec §2.2).
// Hosts use it through hep::audio::AudioSystem (createSystem()).

#include "hep/audio/audio_callback.hpp"
#include "hep/audio/audio_system.hpp"
#include "hep/audio/device.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hep::coreaudio {

inline constexpr const char* kDriver = "coreaudio";

// The backend as a platform-neutral audio system.
std::unique_ptr<audio::AudioSystem> createSystem();

// Every device the HAL exposes, with the channel counts, rates, buffer range
// and declared latencies it really reports. Throws std::runtime_error.
std::vector<audio::DeviceInfo> enumerateDevices();

// An input device and an output device joined in a private aggregate (visible
// only to this process, destroyed with this object): the output device is the
// clock, the input one is drift-compensated by CoreAudio. Both are set to
// `sampleRate` first (an aggregate does not convert rates) and restored after.
// The aggregate holds the input device's channels first, then the output
// device's. Throws std::runtime_error.
class PairedDevice final : public audio::DevicePair {
public:
    PairedDevice(const std::string& inputUid, const std::string& outputUid, double sampleRate);
    ~PairedDevice() override;
    PairedDevice(const PairedDevice&) = delete;
    PairedDevice& operator=(const PairedDevice&) = delete;
    PairedDevice(PairedDevice&&) = delete;
    PairedDevice& operator=(PairedDevice&&) = delete;

    audio::DeviceInfo info() const override; // the aggregate as the HAL reports it
    const std::string& inputUid() const noexcept override { return inputUid_; }
    const std::string& outputUid() const noexcept override { return outputUid_; }
    // Where the output device's channels start among the aggregate's outputs.
    std::uint32_t outputOffset() const noexcept override { return outputOffset_; }

private:
    struct Restore {
        std::uint32_t device = 0;
        double rate = 0.0; // before pairing
        double set = 0.0;  // what pairing set
    };
    void destroy() noexcept;

    std::uint32_t id_ = 0; // AudioObjectID
    std::string inputUid_;
    std::string outputUid_;
    std::uint32_t outputOffset_ = 0;
    std::vector<Restore> restore_;
};

using StreamStatus = audio::StreamStatus;

class HalStream final : public audio::AudioStream {
public:
    // Opens config.device: sets and verifies the nominal sample rate and the
    // buffer size, checks the float32 HAL format and the channel counts.
    // Throws std::runtime_error. The callback must outlive the stream.
    HalStream(const audio::StreamConfig& config, audio::AudioCallback& callback);
    ~HalStream() override; // stops, then restores the device's previous rate and buffer size
    HalStream(const HalStream&) = delete;
    HalStream& operator=(const HalStream&) = delete;
    HalStream(HalStream&&) = delete;
    HalStream& operator=(HalStream&&) = delete;

    void start() override; // throws std::runtime_error
    void stop() noexcept override;

    std::uint32_t bufferFrames() const noexcept override; // as accepted by the device
    std::uint32_t maxFrames() const noexcept override;    // largest block the callback can receive
    double sampleRate() const noexcept override;
    StreamStatus status() override; // resets maxCallbackUs

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hep::coreaudio
