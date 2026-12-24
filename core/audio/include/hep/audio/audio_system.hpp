#pragma once

// A platform audio API (CoreAudio, ASIO, WASAPI, ALSA) behind one interface:
// list its devices, join two of them when it can, open a full-duplex stream.
// Hosts (dsp-cli, the desktop app) only see this; each backend implements it.

#include "hep/audio/audio_callback.hpp"
#include "hep/audio/device.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hep::audio {

inline constexpr const char* kDeviceLost = "device disconnected";
inline constexpr const char* kRateChanged = "device sample rate changed";
inline constexpr const char* kOversizedBuffer = "oversized device buffer";

struct StreamStatus {
    std::uint64_t callbacks = 0;
    std::uint64_t overloads = 0;        // driver overload notifications (≈ xrun)
    std::uint64_t oversizedBuffers = 0; // the driver asked for more frames than preallocated: output silenced
    double maxCallbackUs = 0.0;         // worst wall time inside the callback since the last status()
    bool deviceAlive = true;            // false after unplug
    bool sampleRateChanged = false;     // someone changed the device rate while streaming
};

// Why the stream cannot go on (one of the constants above), or nullptr.
const char* streamFailure(const StreamStatus& status) noexcept;

// A running (or ready) stream on one device. The callback must outlive it.
class AudioStream {
public:
    AudioStream() = default;
    virtual ~AudioStream() = default; // stops, restores what opening changed on the device
    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;
    AudioStream(AudioStream&&) = delete;
    AudioStream& operator=(AudioStream&&) = delete;

    virtual void start() = 0; // throws std::runtime_error
    virtual void stop() noexcept = 0;
    virtual std::uint32_t bufferFrames() const noexcept = 0; // as accepted by the device
    virtual std::uint32_t maxFrames() const noexcept = 0;    // largest block the callback can receive
    virtual double sampleRate() const noexcept = 0;
    virtual StreamStatus status() = 0; // resets maxCallbackUs
};

// Inputs from one device, outputs from another, seen as one device. Must
// outlive the stream opened on info().
class DevicePair {
public:
    DevicePair() = default;
    virtual ~DevicePair() = default;
    DevicePair(const DevicePair&) = delete;
    DevicePair& operator=(const DevicePair&) = delete;
    DevicePair(DevicePair&&) = delete;
    DevicePair& operator=(DevicePair&&) = delete;

    virtual DeviceInfo info() const = 0; // input channels first, then the output device's
    virtual const std::string& inputUid() const noexcept = 0;
    virtual const std::string& outputUid() const noexcept = 0;
    // Where the output device's channels start among the pair's outputs.
    virtual std::uint32_t outputOffset() const noexcept = 0;
};

class AudioSystem {
public:
    AudioSystem() = default;
    virtual ~AudioSystem() = default;
    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;
    AudioSystem(AudioSystem&&) = delete;
    AudioSystem& operator=(AudioSystem&&) = delete;

    virtual std::string driver() const = 0; // stable id: "coreaudio", "asio", "wasapi", "alsa"
    virtual std::string name() const = 0;   // for people: "CoreAudio", "ASIO", ...

    // Every device, with what the driver really reports (DeviceInfo::driver set). Throws std::runtime_error.
    virtual std::vector<DeviceInfo> enumerateDevices() = 0;

    virtual bool canPairDevices() const noexcept = 0;
    // Both devices set to sampleRate. Throws std::runtime_error (also when !canPairDevices()).
    virtual std::unique_ptr<DevicePair> pairDevices(const std::string& inputUid, const std::string& outputUid,
                                                    double sampleRate) = 0;

    // Sets and verifies rate and buffer size on config.device. Throws std::runtime_error.
    virtual std::unique_ptr<AudioStream> openStream(const StreamConfig& config, AudioCallback& callback) = 0;
};

} // namespace hep::audio
