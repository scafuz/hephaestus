#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.cabsim" — speaker cabinet approximation with filters (no IR yet): low
// cut, cabinet resonance, mid scoop, presence and a steep 24 dB/oct high cut.
// Stands in until the IR convolution block lands; latency 0.
class CabSimNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.cabsim";
    enum Param : std::uint32_t { kLowCut = 0, kHighCut, kResonanceHz, kResonanceDb, kMidDb, kPresenceDb, kLevel, kCount };

    CabSimNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void updateFilters() noexcept;
    bool smoothing() const noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::array<dsp::LinearSmoother, kCount> values_{};
    std::array<dsp::Biquad, 6> filters_{}; // HPF, resonance, mid, presence, LPF a, LPF b
    dsp::ControlRate control_;
    bool dirty_ = true;
};

} // namespace hep::nodes
