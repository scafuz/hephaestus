#pragma once

// Synth building blocks: band-limited oscillators (PolyBLEP), an ADSR
// envelope and a white-noise source. Real-time safe, header-only.

#include <algorithm>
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

} // namespace hep::dsp
