#pragma once

#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <cstdint>

namespace hep::nodes {

// "hep.gate" — noise gate / downward expander, mono. A peak detector opens the
// gate above the threshold; it closes when the level stays below
// threshold − hysteresis for longer than the hold time. Closed lowers the
// signal by `range` dB (−90 is effectively a mute).
// The gain moves in dB with attack (opening) and release (closing) times.
// Publishes the gain reduction as meter "gr". Latency: 0 samples.
class GateNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.gate";
    enum Param : std::uint32_t { kThreshold = 0, kRange, kAttack, kHold, kRelease, kHysteresis };

    GateNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void updateTimes() noexcept;
    bool updateState(float x) noexcept; // true = open

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double attackMs_ = 0.5;
    double holdMs_ = 20.0;
    double releaseMs_ = 90.0;
    float thresholdLin_ = 0.0f;   // opening level
    float closeLin_ = 0.0f;       // threshold − hysteresis
    double thresholdDb_ = -58.0;
    double hysteresisDb_ = 6.0;
    float rangeDb_ = -40.0f;
    float detectorCoef_ = 0.0f;
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    std::uint32_t holdSamples_ = 0;
    float envelope_ = 0.0f;
    std::uint32_t holdLeft_ = 0;
    bool open_ = false;
    float gainDb_ = 0.0f; // current gain reduction, range ≤ gainDb_ ≤ 0
};

} // namespace hep::nodes
