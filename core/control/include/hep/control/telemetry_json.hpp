#pragma once

// Turns successive engine telemetry snapshots into the values a UI shows:
// peak and RMS (sliding window) in dBFS, peak-hold, clip counters, per-node
// CPU. Control thread only; the caller supplies the clock (testable).

#include "hep/engine/telemetry.hpp"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace hep::control {

struct TelemetryOptions {
    double rmsWindowMs = 300.0;
    double peakHoldMs = 2000.0;
    double cpuWindowMs = 1000.0; // max CPU per node over this window
};

// What the host knows about the audio stream (live device or simulation).
struct HostStatus {
    bool running = false;
    double sampleRate = 0.0;
    std::uint32_t bufferFrames = 0;
    std::uint64_t callbacks = 0;
    std::uint64_t overloads = 0;  // device-reported xruns
    double maxCallbackUs = 0.0;   // since the previous report
};

class TelemetryAggregator {
public:
    explicit TelemetryAggregator(TelemetryOptions options = {}) : options_(options) {}

    // Returns the "telemetry" protocol message (JSON text).
    std::string update(const TelemetrySnapshot& snapshot, const HostStatus& host, double nowMs);

    // Clears clip counters and peak-hold (UI "reset peak / clip").
    void resetHolds();

private:
    struct Window {
        double atMs;
        double sumSquares;
        std::uint64_t samples;
    };
    struct LevelState {
        LevelReading last{};
        std::deque<Window> windows;
        float holdPeak = 0.0f;
        double holdAtMs = 0.0;
        std::uint64_t clipBase = 0;
    };
    struct CpuState {
        TimingReading last{};
        std::deque<std::pair<double, std::uint32_t>> maxima; // (atMs, maxNs)
    };
    struct Levels {
        double peakDb;
        double rmsDb;
        double holdDb;
        std::uint64_t clips;
    };

    Levels advance(LevelState& state, const LevelReading& now, double nowMs);
    std::pair<double, double> advanceCpu(CpuState& state, const TimingReading& now, double nowMs); // mean, max µs

    TelemetryOptions options_;
    std::uint64_t generation_ = 0;
    bool resetRequested_ = false;
    std::vector<LevelState> inputs_;
    std::vector<LevelState> outputs_;
    std::map<std::string, LevelState> nodeIn_;
    std::map<std::string, LevelState> nodeOut_;
    std::map<std::string, CpuState> nodeCpu_;
};

} // namespace hep::control
