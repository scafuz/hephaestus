#pragma once

// Second-order IIR (transposed direct form II, double state) and RBJ cookbook
// designs. Coefficients are computed off the sample loop (control rate).

#include <algorithm>
#include <cmath>

namespace hep::dsp {

struct BiquadCoeffs {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

namespace rbj {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kButterworthQ = 0.70710678118654752;

struct Prototype {
    double cosW;
    double alpha;
};

inline Prototype prototype(double sampleRate, double hz, double q) {
    const double w = 2.0 * kPi * std::clamp(hz, 1.0, sampleRate * 0.49) / sampleRate;
    return {std::cos(w), std::sin(w) / (2.0 * std::max(q, 0.05))};
}

inline BiquadCoeffs normalise(double b0, double b1, double b2, double a0, double a1, double a2) {
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

inline BiquadCoeffs lowpass(double sampleRate, double hz, double q = kButterworthQ) {
    const auto [c, a] = prototype(sampleRate, hz, q);
    return normalise((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + a, -2 * c, 1 - a);
}

inline BiquadCoeffs highpass(double sampleRate, double hz, double q = kButterworthQ) {
    const auto [c, a] = prototype(sampleRate, hz, q);
    return normalise((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + a, -2 * c, 1 - a);
}

// Band-pass with 0 dB at the centre (RBJ "constant peak gain").
inline BiquadCoeffs bandpass(double sampleRate, double hz, double q) {
    const auto [c, a] = prototype(sampleRate, hz, q);
    return normalise(a, 0.0, -a, 1 + a, -2 * c, 1 - a);
}

inline BiquadCoeffs peak(double sampleRate, double hz, double q, double gainDb) {
    const auto [c, a] = prototype(sampleRate, hz, q);
    const double A = std::pow(10.0, gainDb / 40.0);
    return normalise(1 + a * A, -2 * c, 1 - a * A, 1 + a / A, -2 * c, 1 - a / A);
}

// Shelves with slope S = 1 (RBJ): gain applies below (low) or above (high) hz.
inline BiquadCoeffs lowShelf(double sampleRate, double hz, double gainDb) {
    const auto [c, a] = prototype(sampleRate, hz, kButterworthQ);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double r = 2.0 * std::sqrt(A) * a;
    return normalise(A * ((A + 1) - (A - 1) * c + r), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - r),
                     (A + 1) + (A - 1) * c + r, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - r);
}

inline BiquadCoeffs highShelf(double sampleRate, double hz, double gainDb) {
    const auto [c, a] = prototype(sampleRate, hz, kButterworthQ);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double r = 2.0 * std::sqrt(A) * a;
    return normalise(A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r),
                     (A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r);
}

} // namespace rbj

class Biquad {
public:
    void setCoeffs(const BiquadCoeffs& c) noexcept { c_ = c; }
    void reset() noexcept { s1_ = s2_ = 0.0; }

    float process(float in) noexcept {
        const auto x = static_cast<double>(in);
        const double y = c_.b0 * x + s1_;
        s1_ = c_.b1 * x - c_.a1 * y + s2_;
        s2_ = c_.b2 * x - c_.a2 * y;
        return static_cast<float>(y);
    }

private:
    BiquadCoeffs c_{};
    double s1_ = 0.0;
    double s2_ = 0.0;
};

} // namespace hep::dsp
