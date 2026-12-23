#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <span>

namespace hep::nodes {

// "hep.geq" (guitar) and "hep.geq_bass" — graphic EQ: 5, 7 or 11 fixed
// peaking bands of ±12 dB and an output level. The bass voicing moves the
// bands down (lowest 31–40 Hz instead of 63–100 Hz). Each band's Q follows
// the spacing to its neighbours, so a band shapes its own region only.
// Gains glide; the biquads are recomputed at control rate while one moves.
class GraphicEqNode final : public Node {
public:
    static constexpr const char* kGuitarTypeId = "hep.geq";
    static constexpr const char* kBassTypeId = "hep.geq_bass";
    static constexpr std::uint32_t kMaxBands = 11;

    enum class Voicing : std::uint8_t { Guitar, Bass };
    enum Param : std::uint32_t {
        kBands = 0,  // enum: 5, 7, 11
        kBand1 = 1,  // band k (0-based) is kBand1 + k: gain in dB
        kLevel = kBand1 + kMaxBands,
    };

    explicit GraphicEqNode(Voicing voicing);
    static std::unique_ptr<Node> createGuitar(const NodeConfig& config);
    static std::unique_ptr<Node> createBass(const NodeConfig& config);

    // Centre frequencies of a layout (bandCount 5, 7 or 11; anything else gives 7).
    static std::span<const double> centres(Voicing voicing, std::uint32_t bandCount) noexcept;

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    struct Band {
        dsp::LinearSmoother gainDb;
        dsp::Biquad filter;
        double hz = 1000.0;
        double q = 1.4;
        bool dirty = true;
    };

    void useLayout(std::uint32_t bandCount) noexcept;
    void updateCoeffs(Band& b) noexcept;

    Voicing voicing_;
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t active_ = 7;
    std::array<Band, kMaxBands> bands_{};
    dsp::LinearSmoother level_; // linear
    dsp::ControlRate control_;
};

} // namespace hep::nodes
