#pragma once

// Sixteen-line feedback delay network, the tank of the hep.reverb Room, Hall,
// Plate, Ambient and Shimmer models.
//
//   y_i = line_i[len_i + mod_i]                  (read before write)
//   z_i = g_i·(1 − p_i)·y_i + p_i·z_i             (one-pole: H(0) = g_i, H(π) = g_i·r)
//   z_i ← z_i + (k_i − 1)·LP_xover(z_i)            (bass shelf: DC gain g_i·k_i = g_low,i)
//   z_i ← (1 − s)·z_i + s·k·HP(octaveUp(z_i))     (Shimmer lines only)
//   line_i ← Hadamard(z)_i + b_i·input
//
// The Hadamard matrix (scaled by 1/√16) is orthonormal, so the loop gain is the
// largest |g_i·H_i| < 1 for every setting: the network cannot blow up (the
// first-order shelf never exceeds k_i, so the loop gain stays ≤ g_low,i < 1). On the
// shimmer lines k restores the power the crossfades lose (unit power for
// uncorrelated signals, still × g_i < 1) and the high-pass keeps the
// correlated low end, where the octave sum could add up, out of the shifted path. g_i is
// set from the line length so the low-frequency RT60 is `rt60` seconds; the
// damping pole makes the highs decay `hfRatio` times as long, the bass shelf
// makes the lows under `crossoverHz` decay `bassRatio` times as long. Each
// line's length wobbles with its own slow LFO plus smooth random motion, so
// the modes never ring metallically and the movement never repeats.
// prepare() allocates; everything else is real-time safe.

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/reverb_blocks.hpp"
#include "hep/dsp/smooth_random.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

struct StereoSample {
    float left;
    float right;
};

// Row `row` of the unnormalised N×N Hadamard (Sylvester) matrix.
template <std::size_t N> constexpr std::array<float, N> hadamardRow(std::size_t row) {
    std::array<float, N> r{};
    for (std::size_t j = 0; j < N; ++j) r[j] = (std::popcount(j & row) & 1) != 0 ? -1.0f : 1.0f;
    return r;
}

class FdnTank {
public:
    static constexpr std::size_t kLines = 16;
    static constexpr std::size_t kShimmerLines = kLines / 2; // the even lines
    using Lengths = std::array<float, kLines>;

    struct Settings {
        Lengths lengths{};        // samples, ≥ 2 + modulation depth
        double rt60 = 2.0;        // seconds, low frequencies
        double hfRatio = 0.5;     // RT60 at Nyquist / RT60 at DC, (0, 1]
        double bassRatio = 1.0;   // RT60 under the crossover / RT60, > 0
        double crossoverHz = 300.0;
        float modDepth = 0.0f;    // samples, peak delay deviation
        float shimmer = 0.0f;     // 0..1, octave-up share on the shimmer lines
        float randomShare = 0.5f; // modulation: share of smooth random motion (rest: sine)
    };

    void prepare(double sampleRate, std::uint32_t maxLineSamples, double modRateScale = 1.0) {
        sampleRate_ = sampleRate;
        for (std::size_t i = 0; i < kLines; ++i) {
            lines_[i].prepare(maxLineSamples + 4);
        }
        setModRate(modRateScale);
        maxLength_ = static_cast<float>(maxLineSamples);
        for (auto& s : shifters_) s.prepare(sampleRate, kShifterWindowMs);
        shimmerHpCoeff_ = static_cast<float>(1.0 - std::exp(-6.283185307179586 * kShimmerHighPassHz / sampleRate));
        reset();
    }

    void setModRate(double modRateScale) noexcept {
        for (std::size_t i = 0; i < kLines; ++i) {
            lfos_[i].setRate(sampleRate_, kLfoHz[i] * modRateScale);
            randoms_[i].prepare(sampleRate_, kLfoHz[i] * kRandomRateRatio * modRateScale, kRandomSeed + 977u * static_cast<std::uint32_t>(i));
        }
    }

    void reset() noexcept {
        for (std::size_t i = 0; i < kLines; ++i) {
            lines_[i].reset();
            lfos_[i].reset(static_cast<double>(i) / static_cast<double>(kLines));
            damp_[i] = 0.0f;
            bassLow_[i] = 0.0f;
            randoms_[i].reset();
        }
        for (auto& s : shifters_) s.reset();
        shimmerLow_.fill(0.0f);
    }

    // New targets, reached by a per-sample ramp over `rampSamples`
    // (snap: jump there now, used on reset and model changes).
    void configure(const Settings& s, std::uint32_t rampSamples, bool snap) noexcept {
        const float invRamp = 1.0f / static_cast<float>(std::max<std::uint32_t>(1, rampSamples));
        const double hf = std::clamp(s.hfRatio, 0.02, 1.0);
        for (std::size_t i = 0; i < kLines; ++i) {
            const float len = std::clamp(s.lengths[i], 2.0f + s.modDepth, maxLength_ - s.modDepth - 2.0f);
            const double g = decayGain(len, s.rt60);
            const double r = decayGain(len, s.rt60 * hf) / g;
            const auto pole = static_cast<float>((1.0 - r) / (1.0 + r));
            gain_[i] = static_cast<float>(g) * (1.0f - pole);
            pole_[i] = pole;
            shelf_[i] = static_cast<float>(decayGain(len, s.rt60 * std::max(s.bassRatio, 0.1)) / g - 1.0);
            if (snap) length_[i] = len;
            lengthStep_[i] = snap ? 0.0f : (len - length_[i]) * invRamp;
            lengthTarget_[i] = len;
        }
        rampLeft_ = snap ? 0 : rampSamples;
        crossoverCoeff_ = static_cast<float>(1.0 - std::exp(-6.283185307179586 * std::max(s.crossoverHz, 10.0) / sampleRate_));
        modDepth_ = s.modDepth;
        randomShare_ = std::clamp(s.randomShare, 0.0f, 1.0f);
        shimmer_ = std::clamp(s.shimmer, 0.0f, 1.0f);
        shimmerGain_ = shimmerGain(shimmer_) * shimmer_;
    }

    StereoSample process(float input) noexcept {
        advanceLengths();
        std::array<float, kLines> z{};
        for (std::size_t i = 0; i < kLines; ++i) {
            const float wobble = (1.0f - randomShare_) * lfos_[i].next() + randomShare_ * randoms_[i].next();
            y_[i] = readHermite(lines_[i], length_[i] + modDepth_ * wobble - 1.0f);
            damp_[i] = gain_[i] * y_[i] + pole_[i] * damp_[i];
            bassLow_[i] += crossoverCoeff_ * (damp_[i] - bassLow_[i]);
            z[i] = damp_[i] + shelf_[i] * bassLow_[i];
        }
        if (shimmer_ > 0.0f) applyShimmer(z);
        hadamard(z);
        for (std::size_t i = 0; i < kLines; ++i) {
            const float v = z[i] + kInputSigns[i] * kNorm * input;
            lines_[i].write(std::clamp(v, -kSafetyLimit, kSafetyLimit));
        }
        return {tap(kLeftSigns), tap(kRightSigns)};
    }

private:
    static constexpr float kNorm = 0.25f; // 1/√16
    static constexpr double kShifterWindowMs = 50.0;
    static constexpr float kShimmerPower = 0.97f; // a hair under unity: margin on top of g_i
    static constexpr double kShimmerHighPassHz = 150.0;
    static constexpr double kRandomRateRatio = 1.7;  // random points come a bit faster than the sine
    static constexpr std::uint32_t kRandomSeed = 0x2545F491u;
    static constexpr float kSafetyLimit = 32.0f; // never reached by a stable loop: last-resort bound
    static constexpr std::array<double, kLines> kLfoHz{0.29, 0.31, 0.37, 0.41, 0.43, 0.47, 0.53, 0.59,
                                                       0.61, 0.67, 0.71, 0.79, 0.83, 0.89, 0.97, 1.03};
    // Distinct Hadamard rows: input and both outputs see decorrelated line mixes.
    static constexpr std::array<float, kLines> kInputSigns = hadamardRow<kLines>(5);
    static constexpr std::array<float, kLines> kLeftSigns = hadamardRow<kLines>(3);
    static constexpr std::array<float, kLines> kRightSigns = hadamardRow<kLines>(10);

    double decayGain(float lengthSamples, double rt60) const noexcept {
        return std::pow(10.0, -3.0 * static_cast<double>(lengthSamples) / (std::max(rt60, 0.01) * sampleRate_));
    }

    void advanceLengths() noexcept {
        if (rampLeft_ == 0) return;
        --rampLeft_;
        for (std::size_t i = 0; i < kLines; ++i) {
            length_[i] = rampLeft_ == 0 ? lengthTarget_[i] : length_[i] + lengthStep_[i];
        }
    }

    // k with (1 − s)² + s²·k²·P = kShimmerPower (P: shifter power gain).
    static float shimmerGain(float s) noexcept {
        if (s <= 0.0f) return 0.0f;
        const float dry = (1.0f - s) * (1.0f - s);
        return std::sqrt(std::max(kShimmerPower - dry, 0.0f) / (s * s * OctaveUpShifter::kPowerGain));
    }

    void applyShimmer(std::array<float, kLines>& z) noexcept {
        for (std::size_t k = 0; k < kShimmerLines; ++k) {
            const std::size_t i = 2 * k;
            const float up = shifters_[k].process(z[i]);
            shimmerLow_[k] += shimmerHpCoeff_ * (up - shimmerLow_[k]);
            z[i] = (1.0f - shimmer_) * z[i] + shimmerGain_ * (up - shimmerLow_[k]);
        }
    }

    // In-place fast Walsh–Hadamard transform, orthonormal.
    static void hadamard(std::array<float, kLines>& x) noexcept {
        for (std::size_t h = 1; h < kLines; h <<= 1) {
            for (std::size_t i = 0; i < kLines; i += h << 1) {
                for (std::size_t j = i; j < i + h; ++j) {
                    const float a = x[j];
                    const float b = x[j + h];
                    x[j] = a + b;
                    x[j + h] = a - b;
                }
            }
        }
        for (auto& v : x) v *= kNorm;
    }

    float tap(const std::array<float, kLines>& signs) const noexcept {
        float acc = 0.0f;
        for (std::size_t i = 0; i < kLines; ++i) acc += signs[i] * y_[i];
        return acc * kNorm;
    }

    double sampleRate_ = 48000.0;
    float maxLength_ = 1024.0f;
    std::array<DelayLine, kLines> lines_;
    std::array<ParabolicLfo, kLines> lfos_;
    std::array<SmoothRandom, kLines> randoms_;
    std::array<float, kLines> shelf_{};   // k_i − 1
    std::array<float, kLines> bassLow_{}; // crossover low-pass state
    float crossoverCoeff_ = 0.0f;
    std::array<OctaveUpShifter, kShimmerLines> shifters_;
    std::array<float, kLines> y_{};
    std::array<float, kLines> damp_{};
    std::array<float, kLines> gain_{};
    std::array<float, kLines> pole_{};
    std::array<float, kLines> length_{};
    std::array<float, kLines> lengthTarget_{};
    std::array<float, kLines> lengthStep_{};
    std::uint32_t rampLeft_ = 0;
    float modDepth_ = 0.0f;
    float randomShare_ = 0.5f;
    float shimmer_ = 0.0f;
    float shimmerGain_ = 0.0f;
    float shimmerHpCoeff_ = 0.0f;
    std::array<float, kShimmerLines> shimmerLow_{};
};

} // namespace hep::dsp
