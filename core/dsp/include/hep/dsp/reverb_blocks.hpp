#pragma once

// Small building blocks of the reverb algorithms (hep.reverb): Schroeder
// all-pass diffuser, stretched (dispersive) all-pass, cheap sine LFO and an
// octave-up shifter. All allocation happens in prepare(); process paths are
// allocation-free and branch-light.

#include "hep/dsp/delay_line.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

// 4-point cubic Hermite (Catmull–Rom) read at a fractional delay ≥ 1. Inside
// a feedback loop linear interpolation acts as a low-pass that changes with
// the fraction, shortening the treble decay; Hermite stays flat to far higher
// frequencies and never exceeds unity gain.
inline float readHermite(const DelayLine& line, float delay) noexcept {
    const float d = std::max(delay, 1.0f);
    const auto i = static_cast<std::uint32_t>(d);
    const float f = d - static_cast<float>(i);
    const float ym1 = line.read(i - 1);
    const float y0 = line.read(i);
    const float y1 = line.read(i + 1);
    const float y2 = line.read(i + 2);
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * f + c2) * f + c1) * f + y0;
}

// Schroeder all-pass, canonical form: v = x − g·v[n−D], y = g·v + v[n−D].
// Unity gain at every frequency for |g| < 1; smears an impulse into a burst.
class DiffuserAllpass {
public:
    void prepare(std::uint32_t maxDelay) { line_.prepare(maxDelay + 1); }
    void reset() noexcept { line_.reset(); }
    // delay in samples (≥ 1), integer: diffusers do not move.
    float process(float x, std::uint32_t delay, float g) noexcept {
        const float d = line_.read(delay - 1);
        const float v = x - g * d;
        line_.write(v);
        return g * v + d;
    }

private:
    DelayLine line_;
};

// First-order all-pass stretched by K: H(z) = (a + z^−K) / (1 + a·z^−K).
// Its group delay rises from K(1−a)/(1+a) at DC to K(1+a)/(1−a) at fs/(2K):
// a cascade of them is the dispersive "chirp" of a spring.
class StretchedAllpass {
public:
    static constexpr std::uint32_t kMaxStretch = 16;

    void reset() noexcept {
        w_.fill(0.0f);
        pos_ = 0;
    }
    // w[n] = x − a·w[n−K]; y = a·w[n] + w[n−K].
    float process(float x, float a, std::uint32_t k) noexcept {
        const float old = w_[(pos_ - k) & (kMaxStretch - 1)];
        const float w = x - a * old;
        w_[pos_] = w;
        pos_ = (pos_ + 1) & (kMaxStretch - 1);
        return a * w + old;
    }

private:
    std::array<float, kMaxStretch> w_{};
    std::uint32_t pos_ = 0;
};

// Sine-like LFO from two parabolas (continuous slope, ±1), one phase add per
// sample: cheap enough to run one per delay line.
class ParabolicLfo {
public:
    void setRate(double sampleRate, double hz) noexcept { inc_ = hz / sampleRate; }
    void reset(double phase) noexcept { phase_ = phase - std::floor(phase); }
    float next() noexcept {
        const auto p = static_cast<float>(phase_);
        phase_ += inc_;
        if (phase_ >= 1.0) phase_ -= 1.0;
        return shape(p);
    }
    // p in [0, 1): 8p(1−2p) on the first half, mirrored negative on the second.
    static float shape(float p) noexcept {
        if (p < 0.5f) return 8.0f * p * (1.0f - 2.0f * p);
        const float q = p - 0.5f;
        return -8.0f * q * (1.0f - 2.0f * q);
    }

private:
    double phase_ = 0.0;
    double inc_ = 0.0;
};

// Two-head delay-line pitch shifter fixed at +12 semitones (the read heads
// sweep the window at twice the write speed, crossfaded so each head is
// silent where it wraps). Same technique as the pitch node.
class OctaveUpShifter {
public:
    // Mean power gain on uncorrelated heads: E[w² + (1 − w)²] for the bell² crossfade.
    static constexpr float kPowerGain = 0.746f;

    void prepare(double sampleRate, double windowMs) {
        window_ = std::max(16.0, windowMs * 0.001 * sampleRate);
        step_ = -1.0 / window_; // ratio 2: the delay shrinks one sample per sample
        line_.prepare(static_cast<std::uint32_t>(std::ceil(window_)) + 4);
        reset();
    }
    void reset() noexcept {
        line_.reset();
        phase_ = 0.0;
    }
    float process(float x) noexcept {
        line_.write(x);
        phase_ += step_;
        if (phase_ < 0.0) phase_ += 1.0;
        const double other = phase_ >= 0.5 ? phase_ - 0.5 : phase_ + 0.5;
        const float bell = 4.0f * static_cast<float>(phase_ * (1.0 - phase_)); // 0 at the wrap, 1 mid-window
        const float gainA = bell * bell;
        const float a = line_.readFractional(phase_ * window_);
        const float b = line_.readFractional(other * window_);
        return gainA * a + (1.0f - gainA) * b;
    }

private:
    DelayLine line_;
    double window_ = 2048.0;
    double step_ = -1.0 / 2048.0;
    double phase_ = 0.0;
};

} // namespace hep::dsp
