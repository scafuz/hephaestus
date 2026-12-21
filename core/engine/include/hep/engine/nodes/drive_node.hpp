#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/oversampler.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.drive" — overdrive/distortion, mono. Pre-gain into a waveshaper run at
// 2× with a linear-phase half-band (aliasing control), then DC blocker, tone
// low-pass and output level. Latency: 31 samples (oversampler).
class DriveNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.drive";
    enum Param : std::uint32_t { kDrive = 0, kTone, kLevel, kShape };
    enum Shape : std::uint32_t { kSoft = 0, kHard, kAsymmetric };

    DriveNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t latencySamples() const noexcept override { return dsp::Oversampler2x::kLatency; }

private:
    float shape(float x) const noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    dsp::LinearSmoother preGain_;  // linear
    dsp::LinearSmoother level_;    // linear
    dsp::LinearSmoother toneHz_;
    dsp::ControlRate control_;
    dsp::Biquad tight_;            // fixed pre-shaper high-pass: keeps low end from flubbing
    dsp::Biquad tone_;
    dsp::DcBlocker dc_;
    dsp::Oversampler2x os_;
    Shape shape_ = kSoft;
};

} // namespace hep::nodes
