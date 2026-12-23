#pragma once

// Output safety for live streaming (spec §3.3: "muted by default until streaming
// and preset are stable"): outputs stay muted for holdMs after start, then fade in
// linearly over rampMs. Applied by the device host after the engine.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hep::audio {

class SafetyRamp {
public:
    void prepare(double sampleRate, double holdMs, double rampMs) noexcept {
        holdRemaining_ = static_cast<std::uint64_t>(std::llround(std::max(0.0, holdMs) * sampleRate * 0.001));
        rampLength_ = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::llround(rampMs * sampleRate * 0.001)));
        rampPosition_ = 0;
    }

    bool isOpen() const noexcept { return holdRemaining_ == 0 && rampPosition_ >= rampLength_; }

    void apply(float* const* channels, std::uint32_t numChannels, std::uint32_t frames) noexcept {
        if (isOpen()) return;
        for (std::uint32_t i = 0; i < frames; ++i) {
            float g = 1.0f;
            if (holdRemaining_ > 0) {
                --holdRemaining_;
                g = 0.0f;
            } else if (rampPosition_ < rampLength_) {
                g = static_cast<float>(static_cast<double>(rampPosition_) / static_cast<double>(rampLength_));
                ++rampPosition_;
            }
            for (std::uint32_t c = 0; c < numChannels; ++c) channels[c][i] *= g;
        }
    }

private:
    std::uint64_t holdRemaining_ = 0;
    std::uint64_t rampLength_ = 1;
    std::uint64_t rampPosition_ = 0;
};

} // namespace hep::audio
