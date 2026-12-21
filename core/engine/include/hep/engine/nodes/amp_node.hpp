#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/oversampler.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/tone_stack.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <memory>

namespace hep::nodes {

namespace amp {
class TriodeStage;
class PowerStage;
} // namespace amp

// "hep.amp" — simulated guitar/bass amplifier, mono, six generic models
// (Clean, Chime, Crunch, Lead, High Gain, Bass). Run at 2× (Oversampler2x):
// input coupling high-pass → bright cap → 2–4 cascaded triode stages
// (asymmetric grid-conduction/cutoff clipping, coupling high-pass, cathode
// shelf, Miller low-pass; the gain pot sits after the first) → passive
// three-knob tone stack (analytic third-order network, per-model component
// values) → presence/depth (power-amp negative feedback) → push-pull power
// stage driven by master, with supply sag. Then DC blocker and output level.
// Model changes fade out and in (dsp::ModelSwitch). Latency: 31 samples.
class AmpNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.amp";
    enum Param : std::uint32_t {
        kModel = 0, kGain, kBass, kMid, kTreble, kPresence, kDepth, kMaster, kSag, kBright, kLevel
    };
    enum Model : std::uint32_t { kClean = 0, kChime, kCrunch, kLead, kHighGain, kBassAmp, kModelCount };
    static constexpr std::uint32_t kStageCount = 4;

    AmpNode();
    ~AmpNode() override;
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t latencySamples() const noexcept override { return dsp::Oversampler2x::kLatency; }

private:
    void applyModel() noexcept;
    void clearModelState() noexcept;
    void updateControls() noexcept;
    bool controlsSmoothing() const noexcept;
    void advanceControls() noexcept;
    double gainPotFor(double gain) const noexcept;
    double powerDriveFor(double master) const noexcept;
    float amplify(float x, float pot, float drive, float sag) noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double osRate_ = 96000.0;
    std::uint32_t model_ = kCrunch; // requested; the one in use is switch_.current()
    double gain_ = 5.0;
    double master_ = 5.0;
    bool bright_ = false;
    float makeup_ = 1.0f;           // stage 1 gain, stack recovery
    float trim_ = 1.0f;
    dsp::LinearSmoother gainPot_;   // linear, after stage 1
    dsp::LinearSmoother drive_;     // linear, into the power stage
    dsp::LinearSmoother sag_;       // 0..1
    dsp::LinearSmoother level_;     // linear
    dsp::LinearSmoother bass_;      // knob 0..1
    dsp::LinearSmoother mid_;
    dsp::LinearSmoother treble_;
    dsp::LinearSmoother presenceDb_;
    dsp::LinearSmoother depthDb_;
    dsp::LinearSmoother brightDb_;
    dsp::ControlRate control_;
    dsp::Biquad inputHpf_;
    dsp::Biquad brightShelf_;
    std::unique_ptr<std::array<amp::TriodeStage, kStageCount>> stages_;
    dsp::ToneStack stack_;
    dsp::Biquad presence_;
    dsp::Biquad depth_;
    std::unique_ptr<amp::PowerStage> power_;
    dsp::DcBlocker dc_;
    dsp::Oversampler2x os_;
    dsp::ModelSwitch switch_;
};

} // namespace hep::nodes
