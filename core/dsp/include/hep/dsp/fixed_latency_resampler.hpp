#pragma once

// Streaming rational-ratio resampler with a fixed, exactly known delay.
//
// One instance converts a stream at `inRate` to `outRate` (whole Hz). Output n
// is the band-limited input evaluated at time n/outRate − delay, with a
// Kaiser-windowed sinc whose half-width equals the delay: the newest input it
// needs is exactly floor(n·inRate/outRate), so the converter is causal and an
// output appears as soon as that input is pushed.
//
// Chaining A→B and B→A with the same `delaySeconds` (= H / A, H whole) delays
// the round trip by exactly 2·H samples at rate A. After input k of rate A the
// chain has produced at least the outputs 0…k (sometimes one or two more, a
// little early): a caller that emits one output per input, holding the early
// ones, gets a constant 2·H delay for any block split (see NamProcessor).
//
// Coefficients: one row of `taps` per phase (outRate/gcd phases), designed in
// double, stored in float, each row normalised to unit DC gain. configure()
// allocates (control thread); push()/reset() never allocate.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace hep::dsp {

class FixedLatencyResampler {
public:
    static constexpr std::uint32_t kMaxPhases = 4096;

    struct Design {
        double cutoffHz;     // −6 dB point of the low-pass
        double delaySeconds; // also the kernel half-width
        double kaiserBeta;
    };

    // Kaiser design for a transition band [passHz, stopHz] with `attenuationDb`
    // of stopband rejection; the delay is rounded up to `delayUnitHz` samples.
    static Design design(double passHz, double stopHz, double attenuationDb, double delayUnitHz) {
        constexpr double kPi = 3.14159265358979323846;
        const double width = (attenuationDb - 7.95) / (2.285 * 2.0 * kPi * (stopHz - passHz)); // seconds
        const double halfUnits = std::ceil(0.5 * width * delayUnitHz);
        return {0.5 * (passHz + stopHz), halfUnits / delayUnitHz, 0.1102 * (attenuationDb - 8.7)};
    }

    // Returns false when the ratio needs more than kMaxPhases phases.
    bool configure(std::uint32_t inRate, std::uint32_t outRate, const Design& d) {
        const std::uint32_t g = std::gcd(inRate, outRate);
        step_ = inRate / g;
        phases_ = outRate / g;
        if (phases_ > kMaxPhases || inRate == 0 || outRate == 0) return false;
        taps_ = static_cast<std::uint32_t>(std::ceil(2.0 * d.delaySeconds * inRate)) + 1;
        coeffs_.assign(static_cast<std::size_t>(phases_) * taps_, 0.0f);
        for (std::uint32_t r = 0; r < phases_; ++r) designPhase(r, static_cast<double>(inRate), d);
        history_.assign(2 * static_cast<std::size_t>(taps_), 0.0f);
        reset(0.0f);
        return true;
    }

    // Pre-history: every input before the first one equals `value`.
    void reset(float value) noexcept {
        std::fill(history_.begin(), history_.end(), value);
        pos_ = 0;
        phase_ = 0;
        pendingSteps_ = 1; // output 0 needs input 0: one more input
    }

    // Pushes one input sample, writes every output that became available into
    // out[] (at most maxOutputsPerInput()), returns how many.
    std::uint32_t push(float x, float* out) noexcept {
        pos_ = (pos_ == 0 ? taps_ : pos_) - 1;
        history_[pos_] = x;
        history_[pos_ + taps_] = x;
        --pendingSteps_;
        std::uint32_t produced = 0;
        while (pendingSteps_ == 0) {
            out[produced++] = dot(phase_);
            phase_ += step_;
            pendingSteps_ = phase_ / phases_; // inputs to wait for before the next output
            phase_ %= phases_;
        }
        return produced;
    }

    std::uint32_t maxOutputsPerInput() const noexcept { return (phases_ + step_ - 1) / step_; }
    std::uint32_t taps() const noexcept { return taps_; }

private:
    void designPhase(std::uint32_t r, double inRate, const Design& d) {
        constexpr double kPi = 3.14159265358979323846;
        const double i0Beta = besselI0(d.kaiserBeta);
        double sum = 0.0;
        std::vector<double> row(taps_);
        for (std::uint32_t m = 0; m < taps_; ++m) {
            // time from the output instant back to input (newest − m)
            const double t = (static_cast<double>(r) / phases_ + m) / inRate - d.delaySeconds;
            const double u = t / d.delaySeconds;
            if (std::fabs(u) > 1.0) continue;
            const double x = 2.0 * d.cutoffHz * t;
            const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            row[m] = sinc * besselI0(d.kaiserBeta * std::sqrt(1.0 - u * u)) / i0Beta;
            sum += row[m];
        }
        for (std::uint32_t m = 0; m < taps_; ++m) {
            coeffs_[static_cast<std::size_t>(r) * taps_ + m] = static_cast<float>(row[m] / sum);
        }
    }

    float dot(std::uint32_t phase) const noexcept {
        const float* c = &coeffs_[static_cast<std::size_t>(phase) * taps_];
        const float* h = &history_[pos_];
        float acc = 0.0f;
        for (std::uint32_t m = 0; m < taps_; ++m) acc += c[m] * h[m];
        return acc;
    }

    static double besselI0(double x) {
        double sum = 1.0;
        double term = 1.0;
        for (int k = 1; k < 60; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    std::vector<float> coeffs_;
    std::vector<float> history_; // newest first from pos_, mirrored for contiguous reads
    std::uint32_t taps_ = 1;
    std::uint32_t step_ = 1;
    std::uint32_t phases_ = 1;
    std::uint32_t pos_ = 0;
    std::uint32_t phase_ = 0;
    std::uint32_t pendingSteps_ = 0;
};

} // namespace hep::dsp
