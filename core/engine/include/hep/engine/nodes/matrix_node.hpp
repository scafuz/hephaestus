#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace hep::nodes {

// "hep.matrix" — console mix matrix (ADR-0005): every output is its own mix
// of the rows (main L/R, subgroups, FX returns…), with a level, an alignment
// delay (fill and delay speakers) and a mute. Config: rows (1–18, default 2),
// outputs (1–16, default 2). All 12 × 16 crosspoints are declared whatever
// the config, so the parameter list does not depend on it; x_<row>_<output>
// at −90 dB (the default) is off.
class MatrixNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.matrix";
    static constexpr std::uint32_t kMaxRows = 18;
    static constexpr std::uint32_t kMaxOutputs = 16;
    static constexpr double kMaxDelayMs = 250.0;

    MatrixNode(std::uint32_t rows, std::uint32_t outputs);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    struct Output {
        dsp::LinearSmoother level, open;
        double delayMs = 0.0;
        std::uint32_t delay = 0; // samples
        bool mute = false;
        std::vector<float> line;  // allocated in prepare()
        std::uint32_t write = 0;
    };

    NodeDescriptor descriptor_;
    std::uint32_t rows_, outputs_;
    double sampleRate_ = 48000.0;
    std::array<dsp::LinearSmoother, kMaxRows * kMaxOutputs> cross_{};
    std::array<Output, kMaxOutputs> out_{};
};

} // namespace hep::nodes
