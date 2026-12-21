#pragma once

// Topology-preserving-transform state-variable filter (Zavalishin). Stays
// stable and click-free under fast cutoff modulation (wah, auto-wah), unlike a
// direct-form biquad. One call gives low-pass, band-pass and high-pass.

#include <algorithm>
#include <cmath>

namespace hep::dsp {

struct SvfOut {
    float low;
    float band;
    float high;
};

class Svf {
public:
    // Call at control rate: tan() is the expensive part.
    void setCoeffs(double sampleRate, double hz, double q) noexcept {
        const double f = std::clamp(hz, 10.0, sampleRate * 0.45);
        g_ = static_cast<float>(std::tan(3.14159265358979323846 * f / sampleRate));
        k_ = static_cast<float>(1.0 / std::max(q, 0.1));
        a1_ = 1.0f / (1.0f + g_ * (g_ + k_));
    }
    void reset() noexcept { ic1_ = ic2_ = 0.0f; }

    SvfOut process(float x) noexcept {
        const float v3 = x - ic2_;
        const float v1 = a1_ * (ic1_ + g_ * v3);
        const float v2 = ic2_ + g_ * v1;
        ic1_ = 2.0f * v1 - ic1_;
        ic2_ = 2.0f * v2 - ic2_;
        return {v2, v1, x - k_ * v1 - v2};
    }
    float k() const noexcept { return k_; }

private:
    float g_ = 0.0f;
    float k_ = 1.0f;
    float a1_ = 1.0f;
    float ic1_ = 0.0f;
    float ic2_ = 0.0f;
};

// First-order all-pass: unity gain, phase −180° at hz. Building block of phasers.
class Allpass1 {
public:
    static float coeff(double sampleRate, double hz) noexcept {
        const double t = std::tan(3.14159265358979323846 * std::clamp(hz, 10.0, sampleRate * 0.45) / sampleRate);
        return static_cast<float>((t - 1.0) / (t + 1.0));
    }
    void reset() noexcept { z_ = 0.0f; }
    float process(float x, float a) noexcept {
        const float y = a * x + z_;
        z_ = x - a * y;
        return y;
    }

private:
    float z_ = 0.0f;
};

} // namespace hep::dsp
