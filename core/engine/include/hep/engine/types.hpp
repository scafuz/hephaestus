#pragma once

#include <cstdint>

namespace hep {

// Upper bound on graph input/output ports. Hardware: 8 analog + 8 USB = 16;
// leaves room for multi-out plugin variants.
inline constexpr std::uint32_t kMaxGraphPorts = 64;
// Bounds on a graph document (also limits what a UI client can make the control
// thread compile). The UI shows nodes against this budget. A LIVE console of
// 48 channels with 4 inserts each, 8 subgroups and 8 buses needs 275.
inline constexpr std::uint32_t kMaxGraphNodes = 320;
inline constexpr std::uint32_t kMaxGraphConnections = 4096;

// Non-RT preparation parameters. Every node must work at any sample rate
// (plugin hosts choose it) and any block size up to maxBlockFrames.
struct PrepareSpec {
    double sampleRate = 48000.0;
    std::uint32_t maxBlockFrames = 512;
};

struct ProcessContext {
    std::uint32_t frames = 0; // always <= PrepareSpec::maxBlockFrames
    bool offline = false;     // true while a DAW renders faster than real time
    double tempoBpm = 120.0;  // global tempo, for tempo-synced parameters (kMinTempoBpm..kMaxTempoBpm)
};

inline constexpr double kMinTempoBpm = 30.0;
inline constexpr double kMaxTempoBpm = 300.0;
inline constexpr double kDefaultTempoBpm = 120.0;

// Non-owning views of planar audio channels.
struct AudioBus {
    float* const* channels = nullptr;
    std::uint32_t numChannels = 0;
};

struct ConstAudioBus {
    const float* const* channels = nullptr;
    std::uint32_t numChannels = 0;
};

} // namespace hep
