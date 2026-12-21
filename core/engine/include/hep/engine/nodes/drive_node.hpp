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

namespace drive {
class InputGate;
}

// "hep.drive" — overdrive/distortion, mono, five models (Boost, Overdrive,
// Distortion, Fuzz, Bass OD). Pre-filter (high-pass + model pre-emphasis) →
// pre-gain → biased waveshaper run at 2× with a linear-phase half-band
// (aliasing control) → DC blocker → bass/treble shelves → tone low-pass →
// model trim, then clean blend (dry delayed to stay in phase), output level
// and an input-keyed noise gate. Bass OD splits at 150 Hz and keeps the lows
// clean. Model changes fade the distorted path out and in (dsp::ModelSwitch).
// Latency: 31 samples (oversampler), whatever the model.
class DriveNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.drive";
    enum Param : std::uint32_t { kModel = 0, kDrive, kTone, kLevel, kBass, kTreble, kBlend, kBias, kGate };
    enum Model : std::uint32_t { kBoost = 0, kOverdrive, kDistortion, kFuzz, kBassOd, kModelCount };

    DriveNode();
    ~DriveNode() override;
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
        // Writes x, returns the sample written kLatency samples ago.
        float push(float x) noexcept {
            buf[pos] = x;
            pos = pos + 1 == kDelayLen ? 0 : pos + 1;
            return buf[pos];
        }
        void clear() noexcept { buf.fill(0.0f); pos = 0; }
    };

    void applyModel() noexcept;
    void clearModelState() noexcept;
    void updateControls() noexcept;
    double preGainFor(double drive) const noexcept;
    float distort(float x) noexcept;
    float postFilter(float s) noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t model_ = 1;     // requested; the one in use is switch_.current()
    double drive_ = 5.0;
    float bias_ = 0.0f;           // −1..1
    float offset_ = 0.0f;         // clipper offset from bias and model
    float deadZone_ = 0.0f;       // Fuzz starvation, input units
    float trim_ = 1.0f;
    dsp::LinearSmoother preGain_; // linear
    dsp::LinearSmoother level_;   // linear
    dsp::LinearSmoother blend_;   // 0..1
    dsp::LinearSmoother toneHz_;
    dsp::LinearSmoother bassDb_;
    dsp::LinearSmoother trebleDb_;
    dsp::ControlRate control_;
    dsp::Biquad hpf_;             // pre-clip tightness
    dsp::Biquad mid_;             // pre-clip emphasis
    std::array<dsp::Biquad, 2> xoLow_;  // Bass OD: LR4 = two Butterworth sections
    std::array<dsp::Biquad, 2> xoHigh_;
    dsp::Biquad bass_;
    dsp::Biquad treble_;
    dsp::Biquad tone_;
    dsp::DcBlocker dc_;
    dsp::Oversampler2x os_;
    Delay dry_;                   // clean blend, aligned with the oversampled path
    Delay lows_;                  // Bass OD clean lows, aligned likewise
    dsp::ModelSwitch switch_;
    std::unique_ptr<drive::InputGate> gate_;
};

} // namespace hep::nodes
