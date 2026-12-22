#pragma once

// Building blocks of the delay models (hep.delay): a delay line that can be
// "cleared" in O(1) on the audio thread, the feedback-loop filters, a soft
// saturator, a ducking envelope and the backwards window reader of the
// Reverse model. Audio thread: no allocation, no locks.

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smooth_random.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

// DelayLine plus a count of the samples written since the last clear: reads
// older than that return silence, so a model switch empties the line without
// touching the (multi-megabyte) buffer.
class ClearableDelay {
public:
    void prepare(std::uint32_t maxDelaySamples) {
        line_.prepare(maxDelaySamples);
        written_ = 0;
    }
    void reset() noexcept {
        line_.reset();
        written_ = 0;
    }
    void clear() noexcept { written_ = 0; }
    double maxDelay() const noexcept { return static_cast<double>(line_.maxDelay()); }

    void write(float x) noexcept {
        line_.write(x);
        if (written_ < line_.maxDelay() + 2) ++written_;
    }
    // Sample written `delay + 1` samples ago (read before write: a delay of
    // d samples reads d − 1); Hermite interpolation where four samples exist.
    float read(double delay) const noexcept {
        const auto written = static_cast<double>(written_);
        if (delay >= 1.0 && delay + 3.0 < written) return line_.readHermite(delay);
        if (delay + 1.0 < written) return line_.readFractional(delay);
        if (delay >= written || delay < 0.0) return 0.0f;
        // Only the newer of the two interpolated samples is valid.
        const auto i = static_cast<std::uint32_t>(delay);
        return line_.read(i) * static_cast<float>(1.0 - (delay - static_cast<double>(i)));
    }

private:
    DelayLine line_;
    std::uint32_t written_ = 0;
};

// tanh-like rational soft clip, exact ±1 beyond |x| = 3.
inline float softClip(float x) noexcept {
    const float c = std::clamp(x, -3.0f, 3.0f);
    return c * (27.0f + c * c) / (27.0f + 9.0f * c * c);
}

// Unity small-signal gain, loud signals compressed: softClip(d·x)/d.
inline float saturate(float x, float drive) noexcept { return softClip(drive * x) / drive; }

// One-pole high-pass: x − lowpass(x).
class OnePoleHighpass {
public:
    void setCutoff(double sampleRate, double hz) noexcept { lp_.setCutoff(sampleRate, hz); }
    void reset() noexcept { lp_.reset(); }
    float process(float x) noexcept { return x - lp_.process(x); }

private:
    OnePoleLowpass lp_;
};

// Filters in one feedback path: LPF ("tone") then HPF.
struct LoopFilter {
    OnePoleLowpass lowpass;
    OnePoleHighpass highpass;
    void reset() noexcept {
        lowpass.reset();
        highpass.reset();
    }
    float process(float x) noexcept { return highpass.process(lowpass.process(x)); }
};

// Two-pole low-pass (two cascaded one-poles): BBD and tape-head darkening.
struct DarkFilter {
    OnePoleLowpass a, b;
    void setCutoff(double sampleRate, double hz) noexcept {
        a.setCutoff(sampleRate, hz);
        b.setCutoff(sampleRate, hz);
    }
    void reset() noexcept {
        a.reset();
        b.reset();
    }
    float process(float x) noexcept { return b.process(a.process(x)); }
};

// Peak envelope with separate attack and release (one-pole on |x|).
class EnvelopeFollower {
public:
    void prepare(double sampleRate, double attackMs, double releaseMs) noexcept {
        attack_ = coefficient(sampleRate, attackMs);
        release_ = coefficient(sampleRate, releaseMs);
    }
    void reset() noexcept { env_ = 0.0f; }
    float process(float x) noexcept {
        const float a = std::fabs(x);
        env_ += (a > env_ ? attack_ : release_) * (a - env_);
        return env_;
    }

private:
    static float coefficient(double sampleRate, double ms) noexcept {
        return static_cast<float>(1.0 - std::exp(-1.0 / std::max(1.0, ms * 0.001 * sampleRate)));
    }
    float env_ = 0.0f;
    float attack_ = 1.0f;
    float release_ = 1.0f;
};

// Reverse playback: windows of W samples are read backwards (the read head
// moves at −1 while the write head moves at +1, so the delay grows by 2 per
// sample). When a window ends, a new one starts at delay 0 while the old one
// keeps reading backwards and fades out: a linear crossfade of `fade` samples.
// Needs a line of at least 2·(W + fade) samples.
class ReverseReader {
public:
    void reset() noexcept { pos_ = 0.0; }

    float process(const ClearableDelay& line, double window, double fade) noexcept {
        const double w = std::max(window, 4.0);
        const double f = std::min(fade, 0.25 * w);
        if (pos_ >= w) pos_ -= w;
        float y = line.read(2.0 * pos_);
        if (pos_ < f) {
            const auto g = static_cast<float>(pos_ / f);
            y = g * y + (1.0f - g) * line.read(2.0 * (pos_ + w));
        }
        pos_ += 1.0;
        return y;
    }

private:
    double pos_ = 0.0; // samples into the current window
};

// Time changes as a crossfade between two read heads (digital delays): the
// pitch never bends. A change that arrives mid-fade waits for it to finish.
class TimeCrossfade {
public:
    struct Heads {
        double from; // samples
        double to;
        float mix;   // 0 = from, 1 = to
    };
    void prepare(double fadeSamples) noexcept { step_ = 1.0f / static_cast<float>(std::max(fadeSamples, 1.0)); }
    void snap(double samples) noexcept {
        from_ = to_ = pending_ = samples;
        mix_ = 1.0f;
    }
    void setTarget(double samples) noexcept { pending_ = samples; }
    Heads next() noexcept {
        if (mix_ >= 1.0f && std::fabs(pending_ - to_) > 0.5) {
            from_ = to_;
            to_ = pending_;
            mix_ = 0.0f;
        }
        const Heads h{from_, to_, mix_};
        if (mix_ < 1.0f) mix_ = std::min(1.0f, mix_ + step_);
        return h;
    }

private:
    double from_ = 0.0, to_ = 0.0, pending_ = 0.0;
    float mix_ = 1.0f, step_ = 1.0f;
};

} // namespace hep::dsp
