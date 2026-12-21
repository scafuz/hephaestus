#pragma once

// Simulated audio stream for UI development without an interface: a thread
// calls Engine::process at the real-time cadence of the chosen rate/buffer,
// feeding a synthetic "guitar" (decaying plucks, a different note per input).
// Outputs are computed and discarded. Same threading contract as a device.

#include "hep/control/telemetry_json.hpp"
#include "hep/engine/engine.hpp"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace hep::cli {

class SimDriver {
public:
    SimDriver(Engine& engine, std::uint32_t inputs, std::uint32_t outputs, double sampleRate, std::uint32_t frames);
    ~SimDriver();
    SimDriver(const SimDriver&) = delete;
    SimDriver& operator=(const SimDriver&) = delete;

    void start();
    void stop();
    control::HostStatus status(); // maxCallbackUs is since the previous call

private:
    void run();
    void synthesise();

    Engine& engine_;
    double sampleRate_;
    std::uint32_t frames_;
    std::vector<std::vector<float>> in_;
    std::vector<std::vector<float>> out_;
    std::vector<const float*> inPtrs_;
    std::vector<float*> outPtrs_;
    std::uint64_t position_ = 0;

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> callbacks_{0};
    std::atomic<std::uint32_t> maxNs_{0};
};

} // namespace hep::cli
