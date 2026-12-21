#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <vector>

namespace hep::nodes {

// "hep.gain" — N-channel gain with mute and polarity invert. All three are
// folded into one smoothed linear factor, so mute and invert are click-free.
// Config: channels (1-16, default 1).
class GainNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.gain";
    enum Param : std::uint32_t { kGainDb = 0, kMute, kInvert };

    explicit GainNode(std::uint32_t channels);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void updateTarget() noexcept;

    NodeDescriptor descriptor_;
    dsp::LinearSmoother gain_;
    double gainDb_ = 0.0;
    bool mute_ = false;
    bool invert_ = false;
};

} // namespace hep::nodes
