#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <cstdint>

namespace hep::nodes {

// "hep.vocoder" — channel vocoder. Input 0 is the carrier (guitar, synth),
// input 1 the modulator (a voice). Both go through the same bank of band-passes
// (8 to 32 bands, logarithmic from 120 Hz to 7 kHz, two biquads each); the
// envelope of each modulator band sets the level of the matching carrier band.
//  Formant  — shifts the carrier bands against the analysis bands (± 12 st).
//  Noise    — white noise added to the carrier, so consonants come through.
//  Sibilance— the modulator's highs above 6 kHz, mixed straight in.
//  Width    — even bands lean left, odd bands right (0 % = mono).
// Mix crossfades from the carrier (dry) to the vocoder. Latency: 0 samples.
class VocoderNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.vocoder";
    enum Param : std::uint32_t { kBands = 0, kFormant, kAttack, kRelease, kNoise, kSibilance, kWidth, kMix, kLevel };
    static constexpr std::uint32_t kMaxBands = 32;
    static constexpr double kLowHz = 120.0;
    static constexpr double kHighHz = 7000.0;
    static constexpr double kSibilanceHz = 6000.0;

    VocoderNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    struct Band {
        dsp::Biquad analysis[2];
        dsp::Biquad synthesis[2];
        float envelope = 0.0f;
    };

    void updateBands() noexcept;
    void updateEnvelope() noexcept;
    float noise() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t bands_ = 16;
    double formant_ = 0.0;     // semitones
    double attackMs_ = 5.0;
    double releaseMs_ = 60.0;
    bool bandsDirty_ = true;
    float attackCoef_ = 1.0f;
    float releaseCoef_ = 1.0f;
    float makeup_ = 1.0f;
    std::uint32_t seed_ = 0x9e3779b9u;
    std::array<Band, kMaxBands> band_{};
    dsp::Biquad sibilance_[2];
    dsp::LinearSmoother noise_;
    dsp::LinearSmoother sibilanceLevel_;
    dsp::LinearSmoother width_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother level_;
};

} // namespace hep::nodes
