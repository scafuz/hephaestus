#pragma once

#include "hep/engine/graph_desc.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/telemetry.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep {

struct ParamAddress {
    std::uint32_t nodeIndex = 0;
    std::uint32_t paramIndex = 0;
};

// paramIndex that addresses a node's bypass (value 0 or 1) instead of a parameter.
inline constexpr std::uint32_t kBypassParam = 0xFFFFFFFFu;
// Bypass crossfade: long enough not to click, short enough for a footswitch.
inline constexpr double kBypassFadeMs = 10.0;

// Immutable, fully prepared graph: nodes in topological order, every buffer
// preallocated. Built by compileGraph() on the control thread, then handed to
// the Engine, which runs it on the audio thread.
class CompiledGraph {
public:
    ~CompiledGraph();
    CompiledGraph(const CompiledGraph&) = delete;
    CompiledGraph& operator=(const CompiledGraph&) = delete;
    CompiledGraph(CompiledGraph&&) = delete;
    CompiledGraph& operator=(CompiledGraph&&) = delete;

    // --- audio thread -----------------------------------------------------
    // ctx.frames <= maxBlockFrames. Host inputs are copied first, so in/out
    // may alias (in-place hosts). Missing host inputs read as silence; host
    // outputs beyond numOutputs() are left untouched (the Engine clears them).
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept;
    // A parameter that follows a sidechain ignores this until the route is removed.
    // paramIndex == kBypassParam: bypass on (value ≥ 0.5) or off, with a crossfade.
    void setParam(ParamAddress address, double value) noexcept;

    // --- any thread (immutable after compilation) -------------------------
    std::uint32_t numInputs() const noexcept { return numInputs_; }
    std::uint32_t numOutputs() const noexcept { return numOutputs_; }
    std::uint32_t maxBlockFrames() const noexcept { return maxBlockFrames_; }
    double sampleRate() const noexcept { return sampleRate_; }
    // Worst-case latency from any graph input to any graph output.
    std::uint32_t latencySamples() const noexcept { return latencySamples_; }
    // Tempo the graph was saved with; Engine::publish makes it the global tempo.
    double tempoBpm() const noexcept { return tempoBpm_; }
    std::uint32_t nodeCount() const noexcept { return static_cast<std::uint32_t>(nodes_.size()); }
    // Assigned by Engine::publish (0 = never published).
    std::uint64_t generation() const noexcept { return generation_; }

    // --- control thread ---------------------------------------------------
    std::optional<ParamAddress> findParam(std::string_view nodeId, std::string_view paramId) const;
    std::optional<std::uint32_t> findNode(std::string_view nodeId) const;
    const NodeDescriptor& nodeDescriptor(std::uint32_t nodeIndex) const;
    const std::string& nodeId(std::uint32_t nodeIndex) const;
    // Levels, CPU time and node meters, read while the graph is alive.
    NodeReading readNode(std::uint32_t nodeIndex) const;

private:
    friend struct GraphBuilder;
    friend class Engine;
    CompiledGraph() = default;

    struct MixSource {
        std::uint32_t buffer = 0;
        float gain = 1.0f;
    };
    // How one mono input (of a node or of the graph output) gets its signal.
    struct InputPlan {
        std::uint32_t firstSource = 0;
        std::uint32_t numSources = 0;
        std::uint32_t scratchBuffer = 0; // used only when sources must be summed/scaled
        bool direct = true;              // 0 sources, or 1 at unity gain: read it as is
    };
    struct NodeSlot {
        std::unique_ptr<Node> node;
        std::string id;
        std::uint32_t firstInputPlan = 0;
        std::uint32_t firstOutputBuffer = 0;
        std::uint32_t numInputs = 0;
        std::uint32_t numOutputs = 0;
        std::uint32_t firstRoute = 0; // sidechains driving this node's parameters
        std::uint32_t numRoutes = 0;
        bool bypassed = false; // target
        float dry = 0.0f;      // 0 = the node, 1 = its inputs; moves toward the target
    };
    // A parameter of a node that follows another node's level (sidechain.hpp).
    struct SidechainRoute {
        std::uint32_t source = 0; // node slot
        std::uint32_t param = 0;
        SidechainMap map;
        double envelope = 0.0;  // the source level as this route follows it
        double last = -1.0e300; // last value sent to the node
    };

    const float* resolveInput(const InputPlan& plan, std::uint32_t frames) noexcept;
    float* buffer(std::uint32_t index) noexcept;
    void applySidechains(NodeSlot& slot, std::uint32_t frames) noexcept;
    void measurePeak(std::uint32_t slot, std::uint32_t frames) noexcept;
    void runNode(NodeSlot& slot, const ProcessContext& ctx) noexcept;
    void passInputs(const NodeSlot& slot, std::uint32_t frames) noexcept;
    void mixDry(NodeSlot& slot, std::uint32_t frames) noexcept;
    bool isDriven(ParamAddress address) const noexcept;

    static constexpr std::uint32_t kSilenceBuffer = 0;

    std::uint32_t numInputs_ = 0;
    std::uint32_t numOutputs_ = 0;
    std::uint32_t maxBlockFrames_ = 0;
    double sampleRate_ = 0.0;
    std::uint32_t latencySamples_ = 0;
    double tempoBpm_ = 120.0;
    float bypassStep_ = 1.0f; // dry change per sample during a crossfade
    std::uint32_t firstGraphInputBuffer_ = 1;
    std::uint64_t generation_ = 0;

    std::vector<NodeSlot> nodes_;               // topological order
    std::vector<InputPlan> inputPlans_;         // node inputs, contiguous per node
    std::vector<InputPlan> outputPlans_;        // one per graph output
    std::vector<MixSource> sources_;
    std::vector<float> storage_;                // numBuffers * maxBlockFrames_
    std::vector<const float*> readPtrs_;        // per buffer, fixed after compilation
    std::vector<const float*> nodeInPtrs_;      // scratch pointer arrays for Node::process
    std::vector<float*> nodeOutPtrs_;
    std::unique_ptr<NodeTelemetry[]> telemetry_; // one per node, written by the audio thread
    std::vector<SidechainRoute> routes_;         // grouped by target slot
    std::vector<float> peaks_;                   // per slot: output peak of its last block (sources only)
    std::vector<std::uint8_t> isSource_;         // per slot
    std::unique_ptr<std::atomic<float>[]> routeValues_; // per route: value now, for telemetry
};

struct CompileResult {
    std::unique_ptr<CompiledGraph> graph; // null when errors is non-empty
    std::vector<Diagnostic> errors;
    std::vector<Diagnostic> warnings;

    bool ok() const noexcept { return graph != nullptr; }
};

// Validates and compiles. Control thread only: allocates and calls Node::prepare.
// `assets` resolves the files nodes cite ("assets" in the graph); a graph that
// cites none compiles without it.
CompileResult compileGraph(const GraphDesc& desc, const NodeRegistry& registry, const PrepareSpec& spec,
                           const AssetResolver* assets = nullptr);

} // namespace hep
