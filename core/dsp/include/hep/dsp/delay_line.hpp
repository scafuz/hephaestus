#pragma once

// Circular delay line, power-of-two size. Allocates only in prepare().
// read(0) is the most recently written sample; fractional delays use linear
// interpolation.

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

private:
    std::vector<float> buffer_{0.0f, 0.0f};
    std::uint32_t mask_ = 1;
    std::uint32_t write_ = 0;
};

} // namespace hep::dsp
