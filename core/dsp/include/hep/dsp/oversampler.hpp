#pragma once

// 2× oversampling with a linear-phase half-band FIR (Kaiser window), used by
// non-linear stages so harmonics above Nyquist do not fold back as aliasing.
// Up + down together delay the signal by exactly kLatency base-rate samples.

#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class Oversampler2x {
public:
    static constexpr std::uint32_t kTaps = 63; // 4m+3: true half-band
    static constexpr std::uint32_t kLatency = (kTaps - 1) / 2; // 31 base samples

    Oversampler2x() { design(); }

    void reset() noexcept {
        upHist_.fill(0.0f);
        downHist_.fill(0.0f);
        upPos_ = downPos_ = 0;
    }

    // One base-rate sample in, two 2×-rate samples out.
    void up(float x, float& out0, float& out1) noexcept {
        upPos_ = (upPos_ + kPhaseLen - 1) % kPhaseLen;
        upHist_[upPos_] = x;
        float even = 0.0f;
        float odd = 0.0f;
        for (std::uint32_t j = 0; j < kPhaseLen; ++j) {
            const float h = upHist_[(upPos_ + j) % kPhaseLen];
            even += taps_[2 * j] * h;
            if (2 * j + 1 < kTaps) odd += taps_[2 * j + 1] * h;
        }
        out0 = 2.0f * even; // zero-stuffing halves the gain
        out1 = 2.0f * odd;
    }

    // Two 2×-rate samples in (in time order), one base-rate sample out.
    // The output is taken on the even phase (in0): with both filters' delays
    // (31 + 31 at 2×) the total is exactly 31 base samples, no half-sample shift.
    float down(float in0, float in1) noexcept {
        push(in0);
        float y = 0.0f;
        for (std::uint32_t k = 0; k < kTaps; ++k) y += taps_[k] * downHist_[(downPos_ + k) % kTaps];
        push(in1);
        return y;
    }

private:
    static constexpr std::uint32_t kPhaseLen = (kTaps + 1) / 2;
    static constexpr double kKaiserBeta = 9.0; // ≈ -90 dB stopband

    void push(float x) noexcept {
        downPos_ = (downPos_ + kTaps - 1) % kTaps;
        downHist_[downPos_] = x;
    }

    static double besselI0(double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    void design() {
        constexpr double pi = 3.14159265358979323846;
        const double centre = (kTaps - 1) / 2.0;
        double sum = 0.0;
        std::array<double, kTaps> h{};
        for (std::uint32_t n = 0; n < kTaps; ++n) {
            const double t = n - centre;
            const double sinc = t == 0.0 ? 0.5 : std::sin(pi * t / 2.0) / (pi * t); // cutoff fs/4
            const double r = t / centre;
            h[n] = sinc * besselI0(kKaiserBeta * std::sqrt(1.0 - r * r)) / besselI0(kKaiserBeta);
            sum += h[n];
        }
        for (std::uint32_t n = 0; n < kTaps; ++n) taps_[n] = static_cast<float>(h[n] / sum); // unity DC gain
    }

    std::array<float, kTaps> taps_{};
    std::array<float, kPhaseLen> upHist_{};
    std::array<float, kTaps> downHist_{};
    std::uint32_t upPos_ = 0;
    std::uint32_t downPos_ = 0;
};

} // namespace hep::dsp
