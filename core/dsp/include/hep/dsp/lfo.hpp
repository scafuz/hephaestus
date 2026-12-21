#pragma once

// Low-frequency oscillator: phase accumulator in [0, 1), advanced once per
// sample (output independent of block size). Shapes are bipolar, −1..+1.
//
// cycles() is the unwrapped phase (whole cycles since reset + phase). Pass it
// to at() for SampleHold: that shape holds one pseudo-random value per whole
// cycle, chosen by a hash of the cycle index (deterministic, repeatable after
// reset). Every other shape only looks at the fractional part.

#include <cmath>
#include <cstdint>

namespace hep::dsp {

enum class LfoShape : std::uint32_t { Sine = 0, Triangle, Square, SampleHold, Log };

class Lfo {
public:
    void setRate(double sampleRate, double hz) noexcept { inc_ = hz / sampleRate; }
    void reset(double phase = 0.0) noexcept {
        phase_ = phase - std::floor(phase);
        cycle_ = 0;
    }
    double phase() const noexcept { return phase_; }
    double increment() const noexcept { return inc_; }
    double cycles() const noexcept { return static_cast<double>(cycle_) + phase_; }

    // Value at the current phase plus `offset` (in cycles), then advance.
    float next(LfoShape shape, double offset = 0.0) noexcept {
        const float v = at(shape, cycles() + offset);
        advance();
        return v;
    }
    void advance() noexcept {
        phase_ += inc_;
        if (phase_ >= 1.0) {
            phase_ -= 1.0;
            ++cycle_;
        }
    }

    static float at(LfoShape shape, double phase) noexcept {
        const double p = phase - std::floor(phase);
        switch (shape) {
        case LfoShape::Triangle: return static_cast<float>(p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p);
        case LfoShape::Square: return p < 0.5 ? 1.0f : -1.0f;
        case LfoShape::SampleHold: return random(static_cast<std::int64_t>(std::floor(phase)));
        case LfoShape::Log: return logShape(p);
        case LfoShape::Sine: break;
        }
        return static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * p));
    }

    // Deterministic value in −1..+1 for an integer step (splitmix64 hash).
    static float random(std::int64_t step) noexcept {
        auto z = static_cast<std::uint64_t>(step) + 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<float>(static_cast<double>(z >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }

private:
    // Triangle bent by a logarithmic curve: rises fast out of the bottom and
    // dwells near the top, like an exponential sweep heard on a log axis.
    static float logShape(double p) noexcept {
        constexpr double kCurve = 20.0;
        const double tri = p < 0.5 ? 2.0 * p : 2.0 - 2.0 * p; // 0..1
        return static_cast<float>(2.0 * std::log1p(kCurve * tri) / std::log1p(kCurve) - 1.0);
    }

    double phase_ = 0.0;
    double inc_ = 0.0;
    std::uint64_t cycle_ = 0;
};

} // namespace hep::dsp
