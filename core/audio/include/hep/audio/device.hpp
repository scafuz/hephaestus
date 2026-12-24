#pragma once

// Platform-neutral description of audio devices and stream negotiation.
// Backends (CoreAudio, ALSA) fill DeviceInfo from the real hardware; the
// selection logic below is shared, pure and unit tested.
//
// Policy (spec §2.2, §3.1):
//  - one full-duplex device; no aggregate of independent clocks by default;
//  - the engine runs at the device's own rate: never a silent SRC. The requested
//    rate is a preference; a device without it runs at its closest native rate
//    (with a note) unless the request is strict;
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
    std::string driver;    // the audio system that reports it: "coreaudio", "asio", "wasapi", "alsa"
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
    double sampleRate = 0.0; // preferred rate; 0 = automatic (48 kHz when the device has it)
    std::uint32_t bufferFrames = 32;
    // Inputs are not used (they come from a file): any device with outputs
    // will do, e.g. built-in speakers or headphones. inputChannels becomes 0.
    bool outputOnly = false;
    bool strictRate = false; // true: a device without sampleRate is an error, not a fallback
    // Inputs from another device than `device` (which then provides the
    // outputs): the two are paired. Empty or equal to `device` = one device.
    std::string inputDevice{};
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

inline constexpr double kPreferredSampleRate = 48000.0;

// Rate the engine should run a device at: `wanted` if the device has it, else
// (automatic or missing) 48 kHz, the device's current rate, then the closest
// common rate it offers. 0 when the device reports no usable rate.
double chooseSampleRate(const DeviceInfo& device, double wanted);

// The common rates (8 kHz…384 kHz) the device offers, ascending; its current
// rate when it reports none of them. What a UI lists.
std::vector<double> commonSampleRates(const DeviceInfo& device);

// An input device and an output device run as one (macOS pairs them in an
// aggregate, the output device as clock, the input drift-compensated): the
// pair's channels, the common rates both offer, the buffer range both accept.
// uid "pair:<input uid>|<output uid>", transport "Aggregate".
DeviceInfo pairDevices(const DeviceInfo& input, const DeviceInfo& output);

// Chooses a device and negotiates the stream. Automatic choice: full-duplex
// devices, preferring non-aggregate devices with the most channels, then those
// offering the requested rate, then the system default.
DeviceSelection selectDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& request);

} // namespace hep::audio
