#pragma once

// Control-rate ticker. Expensive per-parameter work (filter coefficients) runs
// every kControlInterval samples counted from prepare/reset, never "once per
// block": the output then does not depend on how the host splits blocks
// (rendering with 7, 64 or 4096-frame blocks stays bit-identical).

#include <cstdint>

namespace hep::dsp {

inline constexpr std::uint32_t kControlInterval = 16;

class ControlRate {
public:
    void reset() noexcept { phase_ = 0; }
    // Call once per sample; true on the samples where controls must update.
    bool tick() noexcept {
        const bool due = phase_ == 0;
        phase_ = phase_ + 1 == kControlInterval ? 0 : phase_ + 1;
        return due;
    }

private:
    std::uint32_t phase_ = 0;
};

} // namespace hep::dsp
