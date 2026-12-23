#pragma once

// Pitch-synchronous delay-line shifter for monophonic sources (voice, single
// notes): small, time-varying ratios with no head-swap clicks.
//
// Two read heads move through a delay line at (1 − ratio) samples per sample.
// When the playing head reaches the edge of its range, the other head is put a
// whole number of input periods away (so it reads the same point of the
// waveform) and the output cross-fades to it. Since both heads are in phase the
// fade is inaudible on periodic input; with no period known a fixed fallback is
// used and the fade is just a short blend.
//
// Latency is the playing head's delay: between kMinDelayMs and one or two
// periods more. Allocates only in prepare().

#include "hep/dsp/delay_line.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class SyncShifter {
public:
    static constexpr double kMaxPeriodMs = 25.0;   // 40 Hz
    static constexpr double kFallbackPeriodMs = 8.0;
    static constexpr double kFadeMs = 4.0;
    static constexpr double kMinDelayMs = 1.5;

    void prepare(double sampleRate) {
        sampleRate_ = sampleRate;
        fade_ = std::max(16.0, kFadeMs * 0.001 * sampleRate);
        minDelay_ = kMinDelayMs * 0.001 * sampleRate;
        maxPeriod_ = kMaxPeriodMs * 0.001 * sampleRate;
        // Room for the top of the range (min + 2 periods) plus a fade's worth of drift.
        line_.prepare(static_cast<std::uint32_t>(std::ceil(minDelay_ + 3.0 * maxPeriod_ + fade_)) + 8);
        reset();
    }

    void reset() noexcept {
        line_.reset();
        period_ = kFallbackPeriodMs * 0.001 * sampleRate_;
        delay_ = {minDelay_ + period_, minDelay_ + period_};
        active_ = 0;
        fading_ = false;
        fadePos_ = 0.0;
    }

    /** Delay of the playing head (the shifted signal's latency now). */
    std::uint32_t latencySamples() const noexcept { return static_cast<std::uint32_t>(delay_[active_]); }

    /**
     * One sample. `ratio` = output / input frequency; `periodSamples` = input
     * period (≤ 0 = unknown: the last known one is used).
     */
    float process(float x, double ratio, double periodSamples) noexcept {
        line_.write(x);
        if (periodSamples > 1.0) period_ = std::min(periodSamples, maxPeriod_);
        const double move = 1.0 - ratio;
        delay_[0] += move;
        delay_[1] += move;
        if (!fading_ && outOfRange(delay_[active_], move)) startFade(move);
        const float playing = line_.readHermite(delay_[active_]);
        if (!fading_) return playing;
        const float next = line_.readHermite(delay_[1 - active_]);
        fadePos_ += 1.0 / fade_;
        if (fadePos_ >= 1.0) {
            active_ = 1 - active_;
            fading_ = false;
            return next;
        }
        const auto g = static_cast<float>(0.5 - 0.5 * std::cos(3.141592653589793 * fadePos_));
        return playing + g * (next - playing);
    }

private:
    double top() const noexcept { return minDelay_ + 2.0 * period_ + fade_; }
    double limit() const noexcept { return static_cast<double>(line_.maxDelay()) - 2.0; }

    // Leaving the range: heading under the minimum (pitch up) or over the top (pitch down).
    bool outOfRange(double d, double move) const noexcept {
        return (move < 0.0 && d < minDelay_ + std::fabs(move) * fade_) || (move > 0.0 && d > std::min(top(), limit() - move * fade_));
    }

    // Put the idle head whole periods away, towards the other end of the range.
    void startFade(double move) noexcept {
        const double d = delay_[active_];
        double target = d;
        if (move < 0.0) {
            const double room = std::min(top(), limit()) - d;
            target = d + std::max(1.0, std::floor(room / period_)) * period_;
        } else {
            const double room = d - minDelay_ - move * fade_;
            target = d - std::max(1.0, std::floor(room / period_)) * period_;
        }
        delay_[1 - active_] = std::clamp(target, 1.0, limit());
        fading_ = true;
        fadePos_ = 0.0;
    }

    double sampleRate_ = 48000.0;
    double fade_ = 192.0;
    double minDelay_ = 72.0;
    double maxPeriod_ = 1200.0;
    double period_ = 384.0;
    DelayLine line_;
    std::array<double, 2> delay_{};
    int active_ = 0;
    bool fading_ = false;
    double fadePos_ = 0.0;
};

} // namespace hep::dsp
