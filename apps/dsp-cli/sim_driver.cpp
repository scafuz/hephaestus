#include "sim_driver.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace hep::cli {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPluckPeriodS = 2.0; // a new note every 2 s
constexpr double kDecayPerS = 1.6;    // envelope e^(-t·k)
constexpr double kLevel = 0.5;        // ≈ -6 dBFS at the attack
constexpr double kBaseHz = 82.41;     // low E

} // namespace

SimDriver::SimDriver(Engine& engine, std::uint32_t inputs, std::uint32_t outputs, double sampleRate,
                     std::uint32_t frames)
    : engine_(engine), sampleRate_(sampleRate), frames_(frames), in_(inputs, std::vector<float>(frames)),
      out_(outputs, std::vector<float>(frames)) {
    for (auto& c : in_) inPtrs_.push_back(c.data());
    for (auto& c : out_) outPtrs_.push_back(c.data());
}

SimDriver::~SimDriver() { stop(); }

void SimDriver::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] { run(); });
}

void SimDriver::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

control::HostStatus SimDriver::status() {
    return {running_.load(), sampleRate_, frames_, callbacks_.load(), 0, maxNs_.exchange(0) / 1000.0};
}

void SimDriver::synthesise() {
    for (std::size_t ch = 0; ch < in_.size(); ++ch) {
        const double hz = kBaseHz * std::pow(2.0, static_cast<double>(ch) * 5.0 / 12.0); // fourths, like strings
        for (std::uint32_t i = 0; i < frames_; ++i) {
            const double t = static_cast<double>(position_ + i) / sampleRate_;
            const double sinceAttack = std::fmod(t + 0.25 * static_cast<double>(ch), kPluckPeriodS);
            const double env = kLevel * std::exp(-kDecayPerS * sinceAttack);
            const double tone = std::sin(2.0 * kPi * hz * t) + 0.3 * std::sin(4.0 * kPi * hz * t);
            in_[ch][i] = static_cast<float>(env * tone / 1.3);
        }
    }
    position_ += frames_;
}

void SimDriver::run() {
    using Clock = std::chrono::steady_clock;
    const auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(frames_ / sampleRate_));
    auto next = Clock::now();
    while (running_.load()) {
        synthesise();
        const auto started = Clock::now();
        engine_.process(inPtrs_.data(), static_cast<std::uint32_t>(inPtrs_.size()), outPtrs_.data(),
                        static_cast<std::uint32_t>(outPtrs_.size()), frames_);
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started).count();
        std::uint32_t prev = maxNs_.load();
        const auto value = static_cast<std::uint32_t>(std::clamp<std::int64_t>(ns, 0, UINT32_MAX));
        while (value > prev && !maxNs_.compare_exchange_weak(prev, value)) {
        }
        callbacks_.fetch_add(1);
        next += period;
        std::this_thread::sleep_until(next);
        if (Clock::now() - next > std::chrono::milliseconds(100)) next = Clock::now(); // resync after a stall
    }
}

} // namespace hep::cli
