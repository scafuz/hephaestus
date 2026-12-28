#pragma once

#include "hep/engine/analysis.hpp"

#include "hep/engine/node_descriptor.hpp"
#include "hep/engine/types.hpp"

#include <array>
#include <atomic>
#include <cstdint>

namespace hep {

// Base class of every processing block.
//
// Threading contract:
//  - constructor, prepare(): control thread only; may allocate.
//  - setParam(), reset(), process(), latencySamples(): audio thread; must not
//    allocate, lock, block or throw.
// Lifecycle used by the graph compiler: construct → prepare → setParam (all)
// → reset (snaps smoothers to their targets) → process ...
class Node {
public:
    Node() = default;
    virtual ~Node() = default;
    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;
    Node(Node&&) = delete;
    Node& operator=(Node&&) = delete;

    virtual const NodeDescriptor& descriptor() const noexcept = 0;
    virtual void prepare(const PrepareSpec& spec) = 0;
    virtual void reset() noexcept = 0;

    // value is in the parameter's plain units and already range-checked by
    // the control plane; nodes clamp anyway as a safety net.
    virtual void setParam(std::uint32_t paramIndex, double value) noexcept = 0;

    // in.numChannels == descriptor().numInputs, out.numChannels == descriptor().numOutputs.
    // Input and output buffers never alias.
    virtual void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept = 0;

    virtual std::uint32_t latencySamples() const noexcept { return 0; }
    virtual std::uint32_t tailSamples() const noexcept { return 0; }

    // A spectrum and marks for a display, when the node has one (any thread).
    virtual const Analysis* analysis() const noexcept { return nullptr; }

    // Latest value of meter i (descriptor().meters[i]); any thread.
    float meter(std::uint32_t index) const noexcept {
        return index < kMaxNodeMeters ? meters_[index].load(std::memory_order_relaxed) : 0.0f;
    }

protected:
    // Audio thread: publish a meter value (e.g. the block's max gain reduction).
    void setMeter(std::uint32_t index, float value) noexcept {
        if (index < kMaxNodeMeters) meters_[index].store(value, std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, kMaxNodeMeters> meters_{};
};

} // namespace hep
