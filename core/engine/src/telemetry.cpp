#include "hep/engine/telemetry.hpp"

#include <algorithm>
#include <cmath>

namespace hep {

static_assert(std::atomic<double>::is_always_lock_free, "telemetry needs lock-free double atomics");
static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "telemetry needs lock-free 64-bit atomics");

namespace {

template <typename T> void atomicMax(std::atomic<T>& cell, T value) noexcept {
    T current = cell.load(std::memory_order_relaxed);
    while (value > current && !cell.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
    }
}

} // namespace

void LevelMeter::add(const float* const* channels, std::uint32_t numChannels, std::uint32_t frames) noexcept {
    float peak = 0.0f;
    double sum = 0.0;
    std::uint64_t counted = 0;
    bool nonFinite = false;
    for (std::uint32_t ch = 0; ch < numChannels; ++ch) {
        const float* x = channels[ch];
        if (x == nullptr) continue;
        float chSum = 0.0f;
        for (std::uint32_t i = 0; i < frames; ++i) {
            peak = std::max(peak, std::fabs(x[i]));
            chSum += x[i] * x[i];
        }
        // A NaN/Inf block must not poison the cumulative sum forever.
        if (std::isfinite(chSum)) {
            sum += static_cast<double>(chSum);
        } else {
            nonFinite = true;
        }
        counted += frames;
    }
    if (counted == 0) return;
    // NaN/Inf counts as a clip and shows as full scale, never as a NaN meter.
    const bool clipped = nonFinite || !(peak < kClipLevel);
    if (nonFinite || !std::isfinite(peak)) peak = 1.0f;
    atomicMax(peak_, peak);
    // Single writer: load + store is enough for the cumulative counters.
    sumSquares_.store(sumSquares_.load(std::memory_order_relaxed) + sum, std::memory_order_relaxed);
    samples_.store(samples_.load(std::memory_order_relaxed) + counted, std::memory_order_relaxed);
    if (clipped) clips_.store(clips_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

LevelReading LevelMeter::read() noexcept {
    return LevelReading{takePeak(), sumSquares_.load(std::memory_order_relaxed),
                        samples_.load(std::memory_order_relaxed), clips_.load(std::memory_order_relaxed)};
}

void TimingMeter::add(std::uint64_t ns) noexcept {
    totalNs_.store(totalNs_.load(std::memory_order_relaxed) + ns, std::memory_order_relaxed);
    calls_.store(calls_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    atomicMax(maxNs_, static_cast<std::uint32_t>(std::min<std::uint64_t>(ns, UINT32_MAX)));
}

TimingReading TimingMeter::read() noexcept {
    return TimingReading{totalNs_.load(std::memory_order_relaxed), calls_.load(std::memory_order_relaxed),
                         maxNs_.exchange(0, std::memory_order_relaxed)};
}

} // namespace hep
