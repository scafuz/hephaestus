#pragma once

// Real-time engine shared by every host (plugin, macOS app, dspd, offline CLI).
//
// The engine never owns an audio thread: hosts call process() from theirs.
// It holds ~100 KB of preallocated queues: allocate it on the heap.
//
// Threads:
//  - audio thread:   process()
//  - control thread: everything else. A single control thread is assumed; the
//                    control plane serialises UI, MIDI and host requests.
//
// Graph changes are published as whole CompiledGraph snapshots through an
// atomic pointer; the replaced graph is returned to the control thread via a
// queue and destroyed there (collectGarbage), never on the audio thread.

#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/spsc_queue.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace hep {

struct EngineStats {
    std::uint64_t blocksProcessed = 0;
    std::uint64_t graphSwaps = 0;
    std::uint64_t nonFiniteSamples = 0; // replaced by silence at the output
    std::uint64_t staleParamsDropped = 0;
    std::uint64_t paramQueueFull = 0;
};

class Engine {
public:
    Engine();
    ~Engine(); // audio must be stopped before destruction
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;

    // --- control thread ---------------------------------------------------
    // Publishes a graph; it becomes active at the start of the next block.
    // Returns its generation, used to address parameters.
    std::uint64_t publish(std::unique_ptr<CompiledGraph> graph);

    // Queues a parameter change for the graph of the given generation. Changes
    // addressed to an older graph are dropped on the audio thread. Returns
    // false if the generation was never published, the value is not finite,
    // or the queue is full (the caller may coalesce and retry).
    bool setParam(std::uint64_t generation, ParamAddress address, double value);
    // Bypass on or off for a node of that graph (CompiledGraph::findNode), same queue and rules.
    bool setBypass(std::uint64_t generation, std::uint32_t nodeIndex, bool bypassed) {
        return setParam(generation, ParamAddress{nodeIndex, kBypassParam}, bypassed ? 1.0 : 0.0);
    }

    // Destroys graphs released by the audio thread. Call regularly (publish()
    // also calls it): if the retire queue fills up, new graphs are not adopted
    // and parameter changes addressed to them wait in the queue.
    void collectGarbage();

    EngineStats stats() const;
    // Port levels, per-node levels/CPU/meters of the latest published graph.
    // Peaks are "since the previous call": use a single reader per engine.
    TelemetrySnapshot readTelemetry();
    // Latency of the most recently published graph.
    std::uint32_t latencySamples() const;
    // Global tempo seen by every node (ProcessContext::tempoBpm). publish()
    // sets it from the graph; tap tempo or a MIDI clock change it later.
    void setTempo(double bpm) noexcept;
    double tempo() const noexcept;

    // --- audio thread -----------------------------------------------------
    // Adopts a published graph and the queued parameter changes now, as the next
    // process() would (it does it again, finding nothing new). A plugin calls it
    // before applying host automation with setParamNow().
    void adoptChanges() noexcept;
    // Sets a value on the active graph at once, if it is that generation and the
    // address exists: host automation in the block it arrives in. `value` is a
    // plain value, already quantised. Returns false when it was not applied.
    bool setParamNow(std::uint64_t generation, ParamAddress address, double value) noexcept;

    // Any frame count: blocks larger than the graph's maxBlockFrames are split.
    // Output channels the graph does not drive are cleared. Silence until a
    // graph is published.
    void process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                 std::uint32_t numOutputs, std::uint32_t frames, bool offline = false) noexcept;

private:
    struct ParamChange {
        std::uint64_t generation;
        ParamAddress address;
        double value;
    };

    void adoptPendingGraph() noexcept;
    void applyParamChanges() noexcept;
    void runGraph(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                  std::uint32_t numOutputs, std::uint32_t frames, bool offline) noexcept;
    void sanitizeAndMeter(float* const* outputs, std::uint32_t numOutputs, std::uint32_t frames) noexcept;
    void meterInputs(const float* const* inputs, std::uint32_t numInputs, std::uint32_t frames) noexcept;

    static constexpr std::size_t kParamQueueSize = 4096;
    static constexpr std::size_t kRetireQueueSize = 16;

    // control → audio
    std::atomic<CompiledGraph*> pending_{nullptr};
    SpscQueue<ParamChange, kParamQueueSize> params_;
    // audio → control
    SpscQueue<CompiledGraph*, kRetireQueueSize> retired_;

    CompiledGraph* active_ = nullptr; // audio thread only (and destructor)
    std::uint64_t nextGeneration_ = 1;          // control thread only
    std::atomic<std::uint32_t> latency_{0};
    std::atomic<double> tempo_{kDefaultTempoBpm};

    CompiledGraph* published_ = nullptr; // control thread: latest published (alive until superseded)
    std::array<LevelMeter, kMaxGraphPorts> inputMeters_{};
    std::array<LevelMeter, kMaxGraphPorts> outputMeters_{};
    std::array<const float*, kMaxGraphPorts> inScratch_{};
    std::array<float*, kMaxGraphPorts> outScratch_{};

    std::atomic<std::uint64_t> blocks_{0};
    std::atomic<std::uint64_t> swaps_{0};
    std::atomic<std::uint64_t> nonFinite_{0};
    std::atomic<std::uint64_t> staleParams_{0};
    std::atomic<std::uint64_t> paramQueueFull_{0};
};

} // namespace hep
