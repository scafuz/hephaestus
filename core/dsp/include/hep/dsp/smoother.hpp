#pragma once

// Linear parameter ramp. Advances one step per sample, so the output depends
// only on the sample count, never on the block size: rendering with 1, 32 or
// 4096-frame blocks gives identical results (required by the golden tests).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class LinearSmoother {
public:
    void prepare(double sampleRate, double rampMs) noexcept {
        rampSamples_ = static_cast<std::uint32_t>(std::max(0.0, std::round(sampleRate * rampMs * 0.001)));
        snapTo(target_);
    }

    void snapTo(double value) noexcept {
        current_ = target_ = value;
        step_ = 0.0;
        remaining_ = 0;
    }

    void setTarget(double value) noexcept {
        if (value == target_) {
            return;
        }
        target_ = value;
        if (rampSamples_ == 0) {
            snapTo(value);
            return;
        }
        remaining_ = rampSamples_;
        step_ = (target_ - current_) / static_cast<double>(rampSamples_);
    }

    double next() noexcept {
        if (remaining_ == 0) {
            return current_;
        }
        --remaining_;
        current_ = remaining_ == 0 ? target_ : current_ + step_;
        return current_;
    }

    bool isSmoothing() const noexcept { return remaining_ != 0; }
    double current() const noexcept { return current_; }
    double target() const noexcept { return target_; }

private:
    double current_ = 0.0;
    double target_ = 0.0;
    double step_ = 0.0;
    std::uint32_t rampSamples_ = 0;
    std::uint32_t remaining_ = 0;
};

} // namespace hep::dsp
