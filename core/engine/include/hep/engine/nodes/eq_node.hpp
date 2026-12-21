#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.eq" — 5-band parametric EQ, mono: high-pass, low shelf, three peaks,
// high shelf, low-pass, output level. Frequencies, gains and Q glide; the
// biquads are recomputed at control rate only while a band is moving.
class EqNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.eq";
    enum Param : std::uint32_t {
        kHpf = 0,
        kLowGain, kLowFreq,
        kMid1Gain, kMid1Freq, kMid1Q,
        kMid2Gain, kMid2Freq, kMid2Q,
        kMid3Gain, kMid3Freq, kMid3Q,
        kHighGain, kHighFreq,
        kLpf,
        kOutput,
    };

    EqNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

    enum class BandType : std::uint8_t { HighPass, LowShelf, Peak, HighShelf, LowPass };
    struct Band {
        BandType type = BandType::Peak;
        dsp::LinearSmoother freq;
        dsp::LinearSmoother gainDb;
        dsp::LinearSmoother q;
        dsp::Biquad filter;
        bool dirty = false; // coefficients lag the smoothers
    };
    static constexpr std::uint32_t kBands = 7;

private:
    void updateCoeffs(Band& b) noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::array<Band, kBands> bands_{};
    dsp::LinearSmoother output_; // linear
    dsp::ControlRate control_;
};

} // namespace hep::nodes
