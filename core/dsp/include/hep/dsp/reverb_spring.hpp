#pragma once

// Spring tank model of hep.reverb (after Välimäki, Parker & Abel, "Parametric
// spring reverberation effect", JAES 2010, simplified): two springs, each a
// delay loop holding a cascade of stretched all-passes. The cascade delays
// each frequency differently (dispersion), so every round trip arrives as a
// chirp — the spring "boing". A one-pole low-pass in the loop darkens the
// repeats; the loop gain is set from the round-trip time so `rt60` is the
// decay time. Loop gain ≤ g < 1: unconditionally stable.

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/reverb_blocks.hpp"
#include "hep/dsp/reverb_fdn.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class SpringTank {
public:
    static constexpr std::size_t kSprings = 2;
    static constexpr std::size_t kStages = 32;
    static constexpr double kChirpTopHz = 4200.0; // dispersion band edge (spring transition frequency)

    struct Settings {
        std::array<float, kSprings> lengths{}; // samples
        double rt60 = 2.0;
        double toneHz = 3500.0;  // loop low-pass cutoff
        float dispersion = 0.6f; // all-pass coefficient, 0..0.85
        float modDepth = 0.0f;   // samples
    };

    void prepare(double sampleRate, std::uint32_t maxLineSamples) {
        sampleRate_ = sampleRate;
        stretch_ = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(sampleRate / (2.0 * kChirpTopHz))),
                                             1, StretchedAllpass::kMaxStretch - 1);
        maxLength_ = static_cast<float>(maxLineSamples);
        for (std::size_t s = 0; s < kSprings; ++s) {
            springs_[s].line.prepare(maxLineSamples + 4);
            springs_[s].lfo.setRate(sampleRate, s == 0 ? 0.43 : 0.57);
        }
        reset();
    }

    void reset() noexcept {
        for (std::size_t s = 0; s < kSprings; ++s) {
            auto& sp = springs_[s];
            sp.line.reset();
            for (auto& ap : sp.stages) ap.reset();
            sp.tone = 0.0f;
            sp.lfo.reset(0.5 * static_cast<double>(s));
        }
    }

    void configure(const Settings& st, std::uint32_t rampSamples, bool snap) noexcept {
        const float invRamp = 1.0f / static_cast<float>(std::max<std::uint32_t>(1, rampSamples));
        dispersion_ = std::clamp(st.dispersion, 0.0f, 0.9f);
        modDepth_ = st.modDepth;
        toneCoeff_ = static_cast<float>(1.0 - std::exp(-6.283185307179586 * st.toneHz / sampleRate_));
        // Round trip: the line plus the cascade's group delay (geometric mean of its DC and band-edge delays).
        const double cascadeDelay = static_cast<double>(kStages * stretch_);
        for (std::size_t s = 0; s < kSprings; ++s) {
            auto& sp = springs_[s];
            const float len = std::clamp(st.lengths[s], 2.0f + modDepth_, maxLength_ - modDepth_ - 2.0f);
            const double loop = static_cast<double>(len) + cascadeDelay;
            sp.gain = static_cast<float>(std::pow(10.0, -3.0 * loop / (std::max(st.rt60, 0.01) * sampleRate_)));
            if (snap) sp.length = len;
            sp.step = snap ? 0.0f : (len - sp.length) * invRamp;
            sp.target = len;
        }
        rampLeft_ = snap ? 0 : rampSamples;
    }

    // Mostly-mono output: each side is dominated by one spring.
    StereoSample process(float input) noexcept {
        advanceLengths();
        const float a = runSpring(springs_[0], input);
        const float b = runSpring(springs_[1], input);
        return {kMain * a + kBleed * b, kBleed * a + kMain * b};
    }

private:
    static constexpr float kMain = 0.75f;
    static constexpr float kBleed = 0.35f;
    static constexpr float kSafetyLimit = 32.0f;

    struct Spring {
        DelayLine line;
        std::array<StretchedAllpass, kStages> stages;
        ParabolicLfo lfo;
        float tone = 0.0f;
        float gain = 0.0f;
        float length = 2.0f;
        float target = 2.0f;
        float step = 0.0f;
    };

    float runSpring(Spring& sp, float input) noexcept {
        float x = sp.line.readFractional(static_cast<double>(sp.length + modDepth_ * sp.lfo.next() - 1.0f));
        for (auto& ap : sp.stages) x = ap.process(x, dispersion_, stretch_);
        sp.tone += toneCoeff_ * (x - sp.tone);
        sp.line.write(std::clamp(input + sp.gain * sp.tone, -kSafetyLimit, kSafetyLimit));
        return sp.tone;
    }

    void advanceLengths() noexcept {
        if (rampLeft_ == 0) return;
        --rampLeft_;
        for (auto& sp : springs_) sp.length = rampLeft_ == 0 ? sp.target : sp.length + sp.step;
    }

    double sampleRate_ = 48000.0;
    float maxLength_ = 1024.0f;
    std::uint32_t stretch_ = 6;
    std::array<Spring, kSprings> springs_;
    std::uint32_t rampLeft_ = 0;
    float dispersion_ = 0.6f;
    float toneCoeff_ = 0.5f;
    float modDepth_ = 0.0f;
};

} // namespace hep::dsp
