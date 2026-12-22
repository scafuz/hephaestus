#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/oversampler.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <memory>

namespace hep::nodes {

namespace preamp {
class GainStage;
}

// "hep.preamp" — a preamplifier built from 1 to 3 gain stages of one device:
// three valves (12AX7 and 12AT7 triodes, EF86 pentode), a JFET, silicon and
// germanium transistors, an op-amp. Bright cap → input gain (drive) →
// stages, each with its coupling high-pass, bypass shelf, bandwidth low-pass
// and inverting transfer curve → optional clipping diodes (silicon,
// germanium, LED, asymmetric), all at 2× → DC blocker → bass / mid / treble →
// level, with a clean blend (dry delayed to stay in phase). The output is
// normalised so that level 0 dB sits near the bypassed guitar whatever the
// device, stages and drive. Device, stages and diodes change with a short
// fade (dsp::ModelSwitch). Latency: 31 samples (oversampler).
class PreampNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.preamp";
    static constexpr std::uint32_t kMaxStages = 3;
    enum Param : std::uint32_t { kDevice = 0, kStages, kDrive, kClip, kBass, kMid, kTreble, kLevel, kBright, kBias, kBlend };
    enum Device : std::uint32_t { k12AX7 = 0, k12AT7, kEF86, kJfet, kSilicon, kGermanium, kOpAmp, kDeviceCount };
    enum Clip : std::uint32_t { kClipOff = 0, kClipSilicon, kClipGermanium, kClipLed, kClipAsymmetric, kClipCount };

    PreampNode();
    ~PreampNode() override;
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t latencySamples() const noexcept override { return dsp::Oversampler2x::kLatency; }

private:
    static constexpr std::uint32_t kDelayLen = dsp::Oversampler2x::kLatency + 1;
    struct Delay {
        std::array<float, kDelayLen> buf{};
        std::uint32_t pos = 0;
        float push(float x) noexcept {
            buf[pos] = x;
            pos = pos + 1 == kDelayLen ? 0 : pos + 1;
            return buf[pos];
        }
        void clear() noexcept { buf.fill(0.0f); pos = 0; }
    };

    std::uint32_t voicing() const noexcept; // device, stages and diodes in one switch key
    void applyVoicing() noexcept;
    void clearVoicingState() noexcept;
    void updateGain() noexcept;
    void updateTone() noexcept;
    float amplify(float x) noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t device_ = k12AX7;
    std::uint32_t stages_ = 2;
    std::uint32_t clip_ = kClipOff;
    std::uint32_t activeDevice_ = k12AX7; // the voicing in use, behind switch_
    std::uint32_t activeStages_ = 2;
    std::uint32_t activeClip_ = kClipOff;
    double drive_ = 5.0;
    float bias_ = 0.0f;
    bool bright_ = false;
    dsp::LinearSmoother inGain_;
    dsp::LinearSmoother trim_;
    dsp::LinearSmoother level_;
    dsp::LinearSmoother blend_;
    dsp::LinearSmoother bassDb_;
    dsp::LinearSmoother midDb_;
    dsp::LinearSmoother trebleDb_;
    dsp::ControlRate control_;
    dsp::Biquad brightShelf_;     // 2×
    std::array<std::unique_ptr<preamp::GainStage>, kMaxStages> stage_;
    dsp::Biquad bass_;
    dsp::Biquad mid_;
    dsp::Biquad treble_;
    dsp::DcBlocker dc_;
    dsp::Oversampler2x os_;
    Delay dry_;
    dsp::ModelSwitch switch_;
};

} // namespace hep::nodes
