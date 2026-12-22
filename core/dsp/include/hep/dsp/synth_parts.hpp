#pragma once

// Synth building blocks: band-limited oscillators (PolyBLEP), an ADSR
// envelope, a white-noise source, a delay-line pitch-shift head and a stereo
// string-machine ensemble. Real-time safe once prepared, header-only.

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/lfo.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

enum class Wave : std::uint8_t { Saw = 0, Square, Triangle, Sine };

// Polynomial band-limited step: subtracts most of the aliasing of a naive
// discontinuity at phase 0. t = phase (0..1), dt = phase increment.
inline float polyBlep(float t, float dt) noexcept {
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

class BlepOscillator {
public:
    void reset(float phase = 0.0f) noexcept { phase_ = phase; }

    // One sample at `dt` = frequency / sample rate (kept below Nyquist).
    float next(Wave wave, float dt) noexcept {
        dt = std::clamp(dt, 0.0f, 0.45f);
        const float t = phase_;
        float y = 0.0f;
        switch (wave) {
        case Wave::Saw: y = 2.0f * t - 1.0f - polyBlep(t, dt); break;
        case Wave::Square: {
            const float t2 = t + 0.5f >= 1.0f ? t - 0.5f : t + 0.5f;
            y = (t < 0.5f ? 1.0f : -1.0f) + polyBlep(t, dt) - polyBlep(t2, dt);
            break;
        }
        case Wave::Triangle: y = 1.0f - 4.0f * std::fabs(t - 0.5f); break; // harmonics fall at 12 dB/oct: little aliasing
        case Wave::Sine: y = std::sin(6.28318530717958647692f * t); break;
        }
        phase_ += dt;
        if (phase_ >= 1.0f) phase_ -= 1.0f;
        return y;
    }

private:
    float phase_ = 0.0f;
};

// Attack is a linear rise from the current level (no click on retrigger);
// decay and release are exponential, reaching −60 dB of their distance in the
// set time.
class Adsr {
public:
    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate;
        set(attackMs_, decayMs_, static_cast<double>(sustain_), releaseMs_);
    }

    void set(double attackMs, double decayMs, double sustain, double releaseMs) noexcept {
        attackMs_ = attackMs;
        decayMs_ = decayMs;
        sustain_ = static_cast<float>(std::clamp(sustain, 0.0, 1.0));
        releaseMs_ = releaseMs;
        attackStep_ = static_cast<float>(1.0 / std::max(1.0, attackMs * 0.001 * sampleRate_));
        decayCoef_ = coefficient(decayMs);
        releaseCoef_ = coefficient(releaseMs);
    }

    void gate(bool on) noexcept { stage_ = on ? Stage::Attack : (stage_ == Stage::Idle ? Stage::Idle : Stage::Release); }
    void reset() noexcept {
        stage_ = Stage::Idle;
        level_ = 0.0f;
    }

    float next() noexcept {
        switch (stage_) {
        case Stage::Attack:
            level_ += attackStep_;
            if (level_ >= 1.0f) {
                level_ = 1.0f;
                stage_ = Stage::Decay;
            }
            break;
        case Stage::Decay: level_ = sustain_ + (level_ - sustain_) * decayCoef_; break;
        case Stage::Release:
            level_ *= releaseCoef_;
            if (level_ < kSilent) {
                level_ = 0.0f;
                stage_ = Stage::Idle;
            }
            break;
        case Stage::Idle: break;
        }
        return level_;
    }

    float level() const noexcept { return level_; }
    bool active() const noexcept { return stage_ != Stage::Idle; }
    bool releasing() const noexcept { return stage_ == Stage::Release; }

private:
    enum class Stage : std::uint8_t { Idle, Attack, Decay, Release };
    static constexpr float kSilent = 1e-5f;

    float coefficient(double ms) const noexcept {
        const double n = std::max(1.0, ms * 0.001 * sampleRate_);
        return static_cast<float>(std::exp(-std::log(1000.0) / n));
    }

    double sampleRate_ = 48000.0;
    double attackMs_ = 5.0, decayMs_ = 300.0, releaseMs_ = 300.0;
    float sustain_ = 0.8f;
    float attackStep_ = 1.0f;
    float decayCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float level_ = 0.0f;
    Stage stage_ = Stage::Idle;
};

// White noise in −1..1 (xorshift32): deterministic, so renders are repeatable.
class WhiteNoise {
public:
    void reset(std::uint32_t seed = 0x9E3779B9u) noexcept { state_ = seed; }
    float next() noexcept {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return static_cast<float>(state_ >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }

private:
    std::uint32_t state_ = 0x9E3779B9u;
};

// One pitch-shift voice over a shared delay line: two read heads sweep a
// window at the speed that gives `ratio`, cross-faded with raised-cosine gains
// (the classic delay-line shifter of hep.pitch: polyphonic, low CPU).
class ShiftHead {
public:
    void set(double ratio, double windowSamples) noexcept {
        window_ = windowSamples;
        step_ = (1.0 - ratio) / windowSamples;
    }
    void reset() noexcept { phase_ = 0.0; }
    float read(const DelayLine& line) noexcept {
        phase_ += step_;
        phase_ -= std::floor(phase_);
        const double other = phase_ + 0.5 - (phase_ >= 0.5 ? 1.0 : 0.0);
        const auto gainA = static_cast<float>(0.5 - 0.5 * std::cos(6.283185307179586 * phase_));
        return gainA * line.readFractional(phase_ * window_) + (1.0f - gainA) * line.readFractional(other * window_);
    }

private:
    double window_ = 2400.0;
    double step_ = 0.0;
    double phase_ = 0.0;
};

// String-machine ensemble: three slowly modulated delay taps of a mono voice,
// left / centre / right. `amount` crossfades from the dry voice to the
// ensemble, `width` spreads the outer taps from the centre to hard L/R.
class Ensemble {
public:
    void prepare(double sampleRate) {
        sampleRate_ = sampleRate;
        line_.prepare(static_cast<std::uint32_t>((kBaseMs + kDepthMs) * 0.001 * sampleRate) + 4);
        for (std::size_t k = 0; k < kTaps; ++k) lfos_[k].setRate(sampleRate, kRatesHz[k]);
        reset();
    }
    void reset() noexcept {
        line_.reset();
        for (std::size_t k = 0; k < kTaps; ++k) lfos_[k].reset(kPhases[k]);
    }
    struct Out {
        float left;
        float right;
    };
    Out process(float x, float amount, float width) noexcept {
        line_.write(x);
        std::array<float, kTaps> t{};
        for (std::size_t k = 0; k < kTaps; ++k) {
            const double ms = kBaseMs + kDepthMs * 0.5 * (1.0 + static_cast<double>(lfos_[k].next(LfoShape::Sine)));
            t[k] = line_.readFractional(ms * 0.001 * sampleRate_);
        }
        const float side = 0.5f * (t[0] - t[2]) * width;
        const float mid = (t[0] + t[1] + t[2]) / 3.0f;
        return {x + amount * (mid + side - x), x + amount * (mid - side - x)};
    }
    static double tailMs() noexcept { return kBaseMs + kDepthMs; }

private:
    static constexpr std::size_t kTaps = 3;
    static constexpr double kBaseMs = 8.0;
    static constexpr double kDepthMs = 5.0;
    static constexpr std::array<double, kTaps> kRatesHz{0.53, 0.71, 0.89};
    static constexpr std::array<double, kTaps> kPhases{0.0, 0.33, 0.67};
    double sampleRate_ = 48000.0;
    DelayLine line_;
    std::array<Lfo, kTaps> lfos_;
};

} // namespace hep::dsp
