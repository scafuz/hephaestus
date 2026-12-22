#pragma once

// Fast monophonic pitch tracker for the synth: YIN on the input decimated to
// fs/4, over the most recent W + τ samples, so a new note is found as soon as
// it fills one window plus one period (≈ 23 ms for a low E, ≈ 14 ms for a high
// E) rather than after a whole analysis frame.
//
// The difference function is spread evenly over the incoming samples (a fixed
// number of lags per decimated sample), so the output never depends on how the
// host splits blocks and the audio thread never sees a spike. Range ≈ 30 Hz
// (bass B0) to 2 kHz. No allocation: everything lives in fixed arrays.

#include "hep/dsp/one_pole.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class PitchTracker {
public:
    static constexpr std::uint32_t kDecimation = 4;
    static constexpr std::uint32_t kWindow = 96;  // integration window (decimated samples, 8 ms)
    static constexpr std::uint32_t kMaxLag = 400; // ≈ 30 Hz at 12 kHz
    static constexpr std::uint32_t kMinLag = 6;   // 2 kHz
    static constexpr std::uint32_t kFrame = kWindow + kMaxLag;
    static constexpr std::uint32_t kHop = 32;     // a new estimate every ≈ 2.7 ms
    static constexpr std::uint32_t kLagsPerSample = (kMaxLag + kHop - 1) / kHop;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate;
        dc_.prepare(sampleRate, kDcHz);
        for (auto& f : antiAlias_) f.setCutoff(sampleRate, kAntiAliasHz);
        reset();
    }

    void reset() noexcept {
        dc_.reset();
        for (auto& f : antiAlias_) f.reset();
        ring_.fill(0.0f);
        ringPos_ = 0;
        accum_ = 0.0f;
        accumCount_ = 0;
        sinceHop_ = 0;
        nextLag_ = 0;
        samples_ = 0;
        hz_ = 0.0f;
        confidence_ = 0.0f;
        estimateEnd_ = 0;
    }

    // One input sample. True when a new estimate (possibly "no pitch") is ready.
    bool push(float x) noexcept {
        ++samples_;
        float y = dc_.process(x);
        for (auto& f : antiAlias_) y = f.process(y);
        accum_ += y;
        if (++accumCount_ < kDecimation) return false;
        const float decimated = accum_ / kDecimation;
        accum_ = 0.0f;
        accumCount_ = 0;
        ring_[ringPos_] = decimated;
        ringPos_ = (ringPos_ + 1) % kFrame;
        ++sinceHop_; // counts while the previous frame is analysed: one estimate per hop
        if (nextLag_ == 0 && sinceHop_ >= kHop) startFrame();
        return nextLag_ != 0 && analyse();
    }

    float hz() const noexcept { return hz_; }               // 0 = no pitch
    float confidence() const noexcept { return confidence_; } // 0..1 (1 − YIN dip)
    // Input sample count at the end of the window the current estimate looked at.
    std::uint64_t estimateEnd() const noexcept { return estimateEnd_; }
    std::uint64_t samples() const noexcept { return samples_; }
    // Input samples an estimate at `hz` looks back over (window + one period).
    std::uint64_t spanSamples(float hz) const noexcept {
        const double lag = hz > 0.0f ? sampleRate_ / kDecimation / static_cast<double>(hz) : kMaxLag;
        return static_cast<std::uint64_t>((kWindow + lag) * kDecimation);
    }

private:
    static constexpr double kDcHz = 30.0;
    static constexpr double kAntiAliasHz = 1500.0; // also tames upper harmonics (fewer octave errors)
    static constexpr float kThreshold = 0.2f;
    static constexpr float kGateMeanSquare = 1e-7f; // ≈ −70 dBFS RMS

    void startFrame() noexcept {
        sinceHop_ = 0;
        for (std::uint32_t i = 0; i < kFrame; ++i) frame_[i] = ring_[(ringPos_ + i) % kFrame]; // oldest first
        frameEnd_ = samples_;
        nextLag_ = 1;
    }

    // d(τ) over the newest W + τ samples of the frame, a few lags at a time.
    bool analyse() noexcept {
        const std::uint32_t end = std::min(kMaxLag + 1, nextLag_ + kLagsPerSample);
        for (std::uint32_t tau = nextLag_; tau < end; ++tau) {
            const std::uint32_t base = kFrame - kWindow - tau;
            float sum = 0.0f;
            for (std::uint32_t j = 0; j < kWindow; ++j) {
                const float d = frame_[base + j] - frame_[base + j + tau];
                sum += d * d;
            }
            diff_[tau] = sum;
        }
        nextLag_ = end;
        if (nextLag_ <= kMaxLag) return false;
        nextLag_ = 0;
        finish();
        return true;
    }

    // Cumulative mean normalisation, first dip under the threshold, parabolic refinement.
    void finish() noexcept {
        estimateEnd_ = frameEnd_;
        float energy = 0.0f;
        for (std::uint32_t j = kFrame - kWindow; j < kFrame; ++j) energy += frame_[j] * frame_[j];
        if (energy / kWindow < kGateMeanSquare) return noPitch();
        float running = 0.0f;
        cmnd_[0] = 1.0f;
        for (std::uint32_t tau = 1; tau <= kMaxLag; ++tau) {
            running += diff_[tau];
            cmnd_[tau] = running > 0.0f ? diff_[tau] * static_cast<float>(tau) / running : 1.0f;
        }
        std::uint32_t best = 0;
        for (std::uint32_t tau = kMinLag; tau < kMaxLag; ++tau) {
            if (cmnd_[tau] < kThreshold) {
                while (tau + 1 < kMaxLag && cmnd_[tau + 1] < cmnd_[tau]) ++tau; // walk down to the dip
                best = tau;
                break;
            }
        }
        if (best == 0) return noPitch();
        // Refine on the raw difference (less biased than on the normalised one: it matters
        // for high notes, whose period is only a few decimated samples).
        const float a = diff_[best - 1], b = diff_[best], c = diff_[best + 1];
        const float den = a - 2.0f * b + c;
        const double lag = best + (std::fabs(den) > 1e-9f ? 0.5 * static_cast<double>(a - c) / static_cast<double>(den) : 0.0);
        hz_ = static_cast<float>(sampleRate_ / kDecimation / lag);
        confidence_ = std::clamp(1.0f - cmnd_[best], 0.0f, 1.0f);
    }

    void noPitch() noexcept {
        hz_ = 0.0f;
        confidence_ = 0.0f;
    }

    double sampleRate_ = 48000.0;
    DcBlocker dc_;
    std::array<OnePoleLowpass, 2> antiAlias_;
    std::array<float, kFrame> ring_{};
    std::uint32_t ringPos_ = 0;
    float accum_ = 0.0f;
    std::uint32_t accumCount_ = 0;
    std::uint32_t sinceHop_ = 0;
    std::array<float, kFrame> frame_{};
    std::array<float, kMaxLag + 1> diff_{};
    std::array<float, kMaxLag + 1> cmnd_{};
    std::uint32_t nextLag_ = 0; // 0 = idle
    std::uint64_t samples_ = 0;
    std::uint64_t frameEnd_ = 0;
    std::uint64_t estimateEnd_ = 0;
    float hz_ = 0.0f;
    float confidence_ = 0.0f;
};

} // namespace hep::dsp
