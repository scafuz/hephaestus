#pragma once

#include <cmath>

namespace hep::dsp {

// One-pole low-pass: y += a·(x − y). Cheap damping/tone control.
class OnePoleLowpass {
public:
    void setCutoff(double sampleRate, double hz) noexcept {
        a_ = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * hz / sampleRate));
    }
    void reset() noexcept { y_ = 0.0f; }
    float process(float x) noexcept {
        y_ += a_ * (x - y_);
        return y_;
    }

private:
    float a_ = 1.0f;
    float y_ = 0.0f;
};

// DC blocker: y = x − x₋₁ + R·y₋₁ (≈ 10 Hz at 48 kHz with R = 0.9987).
class DcBlocker {
public:
    void prepare(double sampleRate, double hz = 10.0) noexcept {
        r_ = static_cast<float>(std::exp(-2.0 * 3.14159265358979323846 * hz / sampleRate));
    }
    void reset() noexcept { x1_ = y1_ = 0.0f; }
    float process(float x) noexcept {
        const float y = x - x1_ + r_ * y1_;
        x1_ = x;
        y1_ = y;
        return y;
    }

private:
    float r_ = 0.9987f;
    float x1_ = 0.0f;
    float y1_ = 0.0f;
};

} // namespace hep::dsp
