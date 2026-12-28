#pragma once

// Real-time telemetry primitives. The audio thread is the only writer; the
// control thread reads. Levels and timings are *cumulative* (never reset by the
// reader), so readers compute any window by differencing two readings without
// racing the writer. Only the peaks are "since last read" (exchange to 0): use
// a single reader per engine.

#include "hep/engine/node_descriptor.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hep {

// |x| at or above this counts as a clip (≈ -0.01 dBFS).
inline constexpr float kClipLevel = 0.999f;

struct LevelReading {
    float peak = 0.0f;           // max |x| since the previous read
    double sumSquares = 0.0;     // cumulative Σx² over all channels
    std::uint64_t samples = 0;   // cumulative count behind sumSquares
    std::uint64_t clips = 0;     // cumulative blocks that clipped
};

class LevelMeter {
public:
    // Audio thread. Null channels are skipped.
    void add(const float* const* channels, std::uint32_t numChannels, std::uint32_t frames) noexcept;
    // Control thread.
    LevelReading read() noexcept;
    float takePeak() noexcept { return peak_.exchange(0.0f, std::memory_order_relaxed); }

private:
    std::atomic<float> peak_{0.0f};
    std::atomic<double> sumSquares_{0.0};
    std::atomic<std::uint64_t> samples_{0};
    std::atomic<std::uint64_t> clips_{0};
};

struct TimingReading {
    std::uint64_t totalNs = 0; // cumulative
    std::uint64_t calls = 0;   // cumulative
    std::uint32_t maxNs = 0;   // max single call since the previous read
};

class TimingMeter {
public:
    void add(std::uint64_t ns) noexcept; // audio thread
    TimingReading read() noexcept;       // control thread

private:
    std::atomic<std::uint64_t> totalNs_{0};
    std::atomic<std::uint64_t> calls_{0};
    std::atomic<std::uint32_t> maxNs_{0};
};

// Per node of a compiled graph.
struct NodeTelemetry {
    LevelMeter input;
    LevelMeter output;
    TimingMeter timing;
};

struct NodeReading {
    std::string id;
    std::string type;
    LevelReading input;
    LevelReading output;
    TimingReading timing;
    std::vector<std::string> meterIds; // descriptor order
    std::vector<float> meters;
    std::vector<std::string> modIds; // parameters following a sidechain
    std::vector<float> mods;         // their values now, plain units
    // The node's display analysis (Node::analysis), when it has one.
    bool hasAnalysis = false;
    double bandLoHz = 0.0, bandHiHz = 0.0;
    std::vector<float> bands;                    // dB
    std::vector<std::pair<float, float>> marks;  // in use: { Hz, cut dB }
};

struct TelemetrySnapshot {
    std::uint64_t generation = 0; // 0 = no graph published
    std::uint32_t latencySamples = 0;
    std::vector<LevelReading> inputs;  // graph input ports
    std::vector<LevelReading> outputs; // graph output ports
    std::vector<NodeReading> nodes;    // topological order
    std::uint64_t blocksProcessed = 0;
    std::uint64_t nonFiniteSamples = 0;
};

} // namespace hep
