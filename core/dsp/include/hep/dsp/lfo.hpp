#pragma once

// Low-frequency oscillator: phase accumulator in [0, 1), advanced once per
// sample (output independent of block size). Shapes are bipolar, −1..+1.

#include <cmath>
#include <cstdint>

namespace hep::dsp {

enum class LfoShape : std::uint32_t { Sine = 0, Triangle, Square };

class Lfo {
public:
    void setRate(double sampleRate, double hz) noexcept { inc_ = hz / sampleRate; }
    void reset(double phase = 0.0) noexcept { phase_ = phase - std::floor(phase); }
    double phase() const noexcept { return phase_; }

    // Value at the current phase plus `offset` (in cycles), then advance.
    float next(LfoShape shape, double offset = 0.0) noexcept {
        const float v = at(shape, phase_ + offset);
        advance();
        return v;
    }
    void advance() noexcept {
        phase_ += inc_;
        if (phase_ >= 1.0) phase_ -= 1.0;
    }

    static float at(LfoShape shape, double phase) noexcept {
        const double p = phase - std::floor(phase);
        switch (shape) {
        case LfoShape::Triangle: return static_cast<float>(p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p);
        case LfoShape::Square: return p < 0.5 ? 1.0f : -1.0f;
        case LfoShape::Sine: break;
        }
        return static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * p));
    }

private:
    double phase_ = 0.0;
    double inc_ = 0.0;
};

} // namespace hep::dsp
