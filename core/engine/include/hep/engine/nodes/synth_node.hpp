#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/delay_parts.hpp" // EnvelopeFollower, softClip
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/pitch_tracker.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/dsp/synth_parts.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <cstdint>

namespace hep::nodes {

// "hep.synth" — guitar synth driven by what you play. Two sources, alone or
// together:
//  - Oscillators (leads, bass lines; monophonic): a fast pitch tracker
//    (dsp::PitchTracker) finds the note; two band-limited oscillators, a sub
//    and noise play it. Hammer-ons, slides and bends move the pitch without
//    retriggering (glide); large jumps need two agreeing estimates.
//  - Guitar (pads, chords; polyphonic): your own signal, levelled, with an
//    octave down, an octave up and a square-up. No pitch to wait for: the note
//    starts on the pick.
// Both go through a resonant filter with its own envelope and key tracking,
// an ADSR (or the string's own decay, with Dynamics), an LFO (vibrato that
// fades in after the pick, filter wobble) and a string-machine ensemble that
// makes the pair stereo. Each pick (an onset in the input level) starts a
// note, with velocity from how hard you picked. Mono or stereo in, stereo out:
// the dry keeps its image. Meters: "midi" (note playing, −1 = none), "env".
class SynthNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.synth";
    enum Param : std::uint32_t {
        kSource = 0, kCutoff, kResonance, kFilterEnv, kGlide, kLevel, kDry,
        kWave1, kWave2, kInterval, kDetune, kOscMix, kSub, kNoise, kOctave,
        kDirect, kOctaveDown, kOctaveUp, kSquare,
        kFilterType, kFilterDecay, kKeytrack,
        kAttack, kDecay, kSustain, kRelease, kVelocity, kDynamics,
        kLfoRate, kVibrato, kWobble,
        kEnsemble, kWidth,
        kSensitivity,
        kParamCount
    };
    enum Meter : std::uint32_t { kMeterMidi = 0, kMeterEnv };
    enum Source : std::uint32_t { kOscillators = 0, kGuitar, kBoth };
    enum FilterType : std::uint32_t { kLowpass24 = 0, kLowpass12, kBandpass, kHighpass };

    explicit SynthNode(std::uint32_t inputs);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;

private:
    void follow(float x) noexcept;   // input envelopes, onsets, gate
    void track(bool fresh) noexcept; // pitch decisions
    void trigger() noexcept;         // envelopes start (a pick)
    void startNote(double log2Hz) noexcept;
    void updateControls() noexcept;
    float oscillators(float vibratoOctaves) noexcept;
    float guitar(float x) noexcept;
    float voice(float x) noexcept;   // one synth sample (before ensemble and level)
    bool usesOscillators() const noexcept { return source_ != kGuitar; }
    bool usesGuitar() const noexcept { return source_ != kOscillators; }

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    std::uint64_t now_ = 0;

    // Parameters (plain units).
    std::uint32_t source_ = kOscillators;
    double cutoffHz_ = 1500.0, resonance_ = 0.2, filterEnv_ = 0.5, glideMs_ = 40.0;
    double interval_ = 0.0, detuneCents_ = 8.0, oscMix_ = 0.5, sub_ = 0.0, noise_ = 0.0, octave_ = 0.0;
    float direct_ = 1.0f, octaveDown_ = 0.0f, octaveUp_ = 0.0f, square_ = 0.0f;
    double filterDecayMs_ = 400.0, keytrack_ = 0.5;
    double attackMs_ = 5.0, decayMs_ = 300.0, sustain_ = 0.8, releaseMs_ = 300.0, velocityAmount_ = 0.5;
    float dynamics_ = 0.0f;
    double lfoRateHz_ = 5.0, vibratoCents_ = 0.0, wobble_ = 0.0;
    float ensemble_ = 0.25f, width_ = 1.0f;
    double thresholdGain_ = 0.003;
    dsp::Wave wave1_ = dsp::Wave::Saw, wave2_ = dsp::Wave::Saw;
    std::uint32_t filterType_ = kLowpass24;
    dsp::LinearSmoother level_, dry_;

    // Analysis.
    dsp::PitchTracker tracker_;
    dsp::EnvelopeFollower fastEnv_, slowEnv_;
    float fast_ = 0.0f, slow_ = 0.0f;
    std::uint32_t refractory_ = 0, belowFor_ = 0, velocityWindow_ = 0;
    float velocityPeak_ = 0.0f, onsetLevel_ = 1.0f;
    bool pending_ = false, noteOn_ = false;
    std::uint64_t onsetAt_ = 0;
    std::uint32_t candidates_ = 0;
    double candidate_ = 0.0;

    // Voice.
    double target_ = 0.0, pitch_ = 0.0; // log2(Hz) of the played note, before octave
    double followCoef_ = 1.0;           // one-pole pitch glide, per sample
    bool hasPitch_ = false;
    float velocityGain_ = 1.0f;
    float vibratoFade_ = 0.0f, vibratoStep_ = 0.0f, lfoNow_ = 0.0f;
    dsp::BlepOscillator osc1_, osc2_, subOsc_;
    dsp::WhiteNoise white_;
    dsp::DelayLine guitarLine_;
    dsp::ShiftHead down_, up_;
    dsp::Adsr ampEnv_, filterEnvelope_;
    dsp::Svf stage1_, stage2_;
    dsp::Lfo lfo_;
    dsp::Ensemble ensembleFx_;
    dsp::ControlRate control_;
};

} // namespace hep::nodes
