#pragma once

// Circular delay line, power-of-two size. Allocates only in prepare().
// read(0) is the most recently written sample; fractional delays use linear
// (readFractional) or Hermite (readHermite) interpolation.

#include <cmath>
#include <cstdint>
#include <vector>

namespace hep::dsp {

class DelayLine {
public:
    void prepare(std::uint32_t maxDelaySamples) {
        std::uint32_t size = 1;
        while (size < maxDelaySamples + 2) size <<= 1;
        buffer_.assign(size, 0.0f);
        mask_ = size - 1;
        write_ = 0;
    }
    void reset() noexcept {
        std::fill(buffer_.begin(), buffer_.end(), 0.0f);
        write_ = 0;
    }
    std::uint32_t maxDelay() const noexcept { return mask_ > 1 ? mask_ - 1 : 0; }

    void write(float x) noexcept {
        buffer_[write_] = x;
        write_ = (write_ + 1) & mask_;
    }
    float read(std::uint32_t delay) const noexcept { return buffer_[(write_ - 1 - delay) & mask_]; }
    float readFractional(double delay) const noexcept {
        const double d = std::fmin(std::fmax(delay, 0.0), static_cast<double>(maxDelay()));
        const auto i = static_cast<std::uint32_t>(d);
        const auto frac = static_cast<float>(d - i);
        const float a = read(i);
        const float b = read(i + 1);
        return a + frac * (b - a);
    }
    // Four-point, third-order Hermite: flat response further up than linear
    // interpolation (repeats stay bright, modulation adds no dulling). delay ≥ 1.
    float readHermite(double delay) const noexcept {
        const double d = std::fmin(std::fmax(delay, 1.0), static_cast<double>(maxDelay()) - 1.0);
        const auto i = static_cast<std::uint32_t>(d);
        const auto f = static_cast<float>(d - i);
        const float ym1 = read(i - 1);
        const float y0 = read(i);
        const float y1 = read(i + 1);
        const float y2 = read(i + 2);
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

private:
    std::vector<float> buffer_{0.0f, 0.0f};
    std::uint32_t mask_ = 1;
    std::uint32_t write_ = 0;
};

} // namespace hep::dsp
