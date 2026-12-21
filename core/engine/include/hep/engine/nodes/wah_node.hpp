#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.wah" — resonant band-pass swept between two frequencies, mono.
// The sweep comes from the Position parameter (pedal, MIDI CC / expression),
// from the input envelope (auto-wah) or from an LFO. The sweep is exponential
// in frequency, like a real pedal. Publishes the sweep as meter "position" (%).
class WahNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.wah";
    enum Param : std::uint32_t { kMode = 0, kPosition, kFreqMin, kFreqMax, kQ, kSensitivity, kAttack, kRelease, kRate, kMix };
    enum Mode : std::uint32_t { kPedal = 0, kAuto, kLfo };

    WahNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    float sweep(float x) noexcept; // 0..1
    void updateTimes() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    Mode mode_ = kPedal;
    double freqMin_ = 350.0;
    double freqMax_ = 2200.0;
    double q_ = 4.2;
    double attackMs_ = 12.0;
    double releaseMs_ = 180.0;
    double rateHz_ = 1.0;
    float sensGain_ = 1.0f;
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float envelope_ = 0.0f;
    float lastSweep_ = 0.0f;
    dsp::LinearSmoother position_; // 0..1
    dsp::LinearSmoother mix_;       // 0..1
    dsp::Lfo lfo_;
    dsp::Svf filter_;
    dsp::ControlRate control_;
};

} // namespace hep::nodes
