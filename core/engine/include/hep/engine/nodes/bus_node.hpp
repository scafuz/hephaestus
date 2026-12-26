#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/console_sections.hpp"

#include <cstdint>

namespace hep::nodes {

// "hep.bus" — console stereo bus (ADR-0005): subgroup, FX return or main.
// Its inputs sum whatever is wired to them. Chain: compressor (linked, or an
// external key) → 4-band EQ → fader × mute → balance. Outputs: to main L/R
// (when assigned) and direct L/R (always: for the matrix and the limiter).
// Inputs: L, R, key. Meters: "post" (post-fader peak, dBFS), "gr".
class BusNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.bus";
    enum Port : std::uint32_t { kOutMainL = 0, kOutMainR, kOutDirectL, kOutDirectR, kNumOutputs };
    enum Input : std::uint32_t { kInL = 0, kInR, kInKey, kNumInputs };
    enum Meter : std::uint32_t { kMeterPost = 0, kMeterGr };

    BusNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    NodeDescriptor descriptor_;
    console::CompSection comp_;
    console::EqSection<2> eq_;
    dsp::LinearSmoother fader_, open_, balance_, main_;
    bool mute_ = false, cut_ = false;
    double postEnvelope_ = 0.0, postRelease_ = 0.0;
};

} // namespace hep::nodes
