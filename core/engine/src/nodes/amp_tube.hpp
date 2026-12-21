#pragma once

// Building blocks of hep.amp that run at 2×: the triode preamp stage and the
// push-pull power stage with supply sag. Audio thread only, no allocation.

#include "hep/dsp/biquad.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes::amp {

// Triode transfer curve (input in "grid volts" normalised so that grid
// conduction starts around 1): the positive swing runs into grid conduction
// and rounds off softly at 1; the negative swing runs into cutoff later
// (kCutoff) with a harder knee. The asymmetry gives the even harmonics.
inline constexpr float kCutoff = 1.6f;

inline float triode(float x) noexcept {
    if (x >= 0.0f) return std::tanh(x);
    const float u = -x / kCutoff;
    const float u2 = u * u;
    return -kCutoff * u / std::sqrt(std::sqrt(1.0f + u2 * u2));
}

// One gain stage: input coupling high-pass, cathode-bypass low shelf (the
// lows get less gain), Miller low-pass (input capacitance), gain, triode
// curve. The stage inverts, as a common-cathode stage does: in a cascade the
// next stage clips the other side of the wave.
class TriodeStage {
public:
    void configure(double sampleRate, double couplingHz, double cathodeHz, double cathodeDb, double millerHz,
                   float gain) noexcept {
        coupling_.setCoeffs(dsp::rbj::highpass(sampleRate, couplingHz, 0.5));
        cathode_.setCoeffs(dsp::rbj::lowShelf(sampleRate, cathodeHz, cathodeDb));
        miller_.setCoeffs(dsp::rbj::lowpass(sampleRate, millerHz, 0.5));
        gain_ = gain;
    }
    void reset() noexcept {
        coupling_.reset();
        cathode_.reset();
        miller_.reset();
    }
    float process(float x) noexcept {
        const float v = miller_.process(cathode_.process(coupling_.process(x))) * gain_;
        return -triode(v);
    }

private:
    dsp::Biquad coupling_;
    dsp::Biquad cathode_;
    dsp::Biquad miller_;
    float gain_ = 1.0f;
};

// Push-pull power stage: symmetric saturation (odd harmonics) at the supply
// level. Sag: a follower of the stage's output level drops the supply on hard
// hits (fast attack, slow recovery); a lower supply clips earlier and lower,
// so loud notes are compressed and quiet ones pass untouched.
class PowerStage {
public:
    static constexpr double kAttackMs = 8.0;
    static constexpr double kReleaseMs = 150.0;
    static constexpr float kSagDepth = 1.2f; // supply = 1 / (1 + depth · sag · level)

    void prepare(double sampleRate) noexcept {
        attack_ = coef(sampleRate, kAttackMs);
        release_ = coef(sampleRate, kReleaseMs);
    }
    void reset() noexcept {
        env_ = 0.0f;
        supply_ = 1.0f;
    }
    // x: drive into the stage; sag 0..1.
    float process(float x, float sag) noexcept {
        const float y = supply_ * std::tanh(x / supply_);
        const float level = std::fabs(y);
        env_ = level + (level > env_ ? attack_ : release_) * (env_ - level);
        supply_ = 1.0f / (1.0f + kSagDepth * sag * env_);
        return y;
    }
    float supply() const noexcept { return supply_; }

private:
    static float coef(double sampleRate, double ms) noexcept {
        return static_cast<float>(std::exp(-1.0 / (sampleRate * ms * 0.001)));
    }

    float attack_ = 0.0f;
    float release_ = 0.0f;
    float env_ = 0.0f;
    float supply_ = 1.0f;
};

} // namespace hep::nodes::amp
