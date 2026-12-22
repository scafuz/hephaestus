#pragma once

#include <algorithm>
#include <cstdint>

namespace hep::dsp {

// Smooth random motion in [−1, 1]: a new random point every 1/hz seconds,
// joined by smoothstep curves (no corners: no pitch steps when it moves a
// delay). Deterministic from the seed, so renders repeat exactly.
class SmoothRandom {
public:
    void prepare(double sampleRate, double hz, std::uint32_t seed) noexcept {
        period_ = std::max<std::uint32_t>(2, static_cast<std::uint32_t>(sampleRate / std::max(hz, 0.01)));
        seed_ = seed | 1u;
        reset();
    }
    void reset() noexcept {
        state_ = seed_;
        from_ = 0.0f;
        to_ = draw();
        pos_ = 0;
    }
    float next() noexcept {
        if (pos_ == period_) {
            from_ = to_;
            to_ = draw();
            pos_ = 0;
        }
        const float u = static_cast<float>(pos_++) / static_cast<float>(period_);
        return from_ + (to_ - from_) * u * u * (3.0f - 2.0f * u);
    }

private:
    float draw() noexcept {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return static_cast<float>(state_) * (2.0f / 4294967296.0f) - 1.0f;
    }
    std::uint32_t seed_ = 1, state_ = 1, period_ = 2, pos_ = 0;
    float from_ = 0.0f, to_ = 0.0f;
};

} // namespace hep::dsp
