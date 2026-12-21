#pragma once

// Platform-neutral description of audio devices and stream negotiation.
// Backends (CoreAudio, ALSA) fill DeviceInfo from the real hardware; the
// selection logic below is shared, pure and unit tested.
//
// Policy (spec §2.2, §3.1):
//  - one full-duplex device; no aggregate of independent clocks by default;
//  - the requested sample rate must be supported natively: never a silent SRC;
//  - the buffer size is adapted to the device range, with an explicit note;
//  - channel counts are what the device really exposes, never assumed.

#include "hep/engine/graph_desc.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hep::audio {

struct SampleRateRange {
    double minimum = 0.0;
    double maximum = 0.0;
    bool contains(double sr) const noexcept { return sr >= minimum - 0.5 && sr <= maximum + 0.5; }
};

struct DeviceInfo {
    std::string uid;  // stable identifier (CoreAudio UID, ALSA "hw:CARD=x,DEV=y")
    std::string name; // display name
    std::string manufacturer;
    std::string transport; // "USB", "Built-in", "Bluetooth", "Aggregate", "I2S", ...
    std::uint32_t inputChannels = 0;
    std::uint32_t outputChannels = 0;
    std::vector<SampleRateRange> sampleRates;
    double currentSampleRate = 0.0;
    std::uint32_t minBufferFrames = 0;
    std::uint32_t maxBufferFrames = 0;
    std::uint32_t currentBufferFrames = 0;
    // Latencies declared by the driver (frames). Documentation only: the real
    // round trip must be measured (spec §1.1).
    std::uint32_t inputLatencyFrames = 0;
    std::uint32_t outputLatencyFrames = 0;
    std::uint32_t inputSafetyOffsetFrames = 0;
    std::uint32_t outputSafetyOffsetFrames = 0;
    bool isDefaultInput = false;
    bool isDefaultOutput = false;

    bool isFullDuplex() const noexcept { return inputChannels > 0 && outputChannels > 0; }
    bool supportsSampleRate(double sr) const noexcept;
    bool isAggregate() const noexcept { return transport == "Aggregate" || transport == "Virtual"; }
};

struct StreamRequest {
    std::string device; // exact UID, or case-insensitive part of the name; empty = automatic
    double sampleRate = 48000.0;
    std::uint32_t bufferFrames = 32;
    // Inputs are not used (they come from a file): any device with outputs
    // will do, e.g. built-in speakers or headphones. inputChannels becomes 0.
    bool outputOnly = false;
};

struct StreamConfig {
    DeviceInfo device;
    double sampleRate = 0.0;
    std::uint32_t bufferFrames = 0;
    std::uint32_t inputChannels = 0;  // all channels the device exposes
    std::uint32_t outputChannels = 0;
};

struct DeviceSelection {
    std::optional<StreamConfig> config; // empty when errors is non-empty
    std::vector<Diagnostic> errors;
    std::vector<Diagnostic> notes; // warnings about adaptations and choices made
};

// Chooses a device and negotiates the stream. Automatic choice: full-duplex
// devices supporting the sample rate, preferring non-aggregate devices with
// the most channels, then the system default.
DeviceSelection selectDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& request);

} // namespace hep::audio
