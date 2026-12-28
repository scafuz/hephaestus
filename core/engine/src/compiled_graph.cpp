#include "hep/engine/compiled_graph.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace hep {

CompiledGraph::~CompiledGraph() = default;

float* CompiledGraph::buffer(std::uint32_t index) noexcept {
    return storage_.data() + static_cast<std::size_t>(index) * maxBlockFrames_;
}

const float* CompiledGraph::resolveInput(const InputPlan& plan, std::uint32_t frames) noexcept {
    if (plan.numSources == 0) {
        return readPtrs_[kSilenceBuffer];
    }
    if (plan.direct) {
        return readPtrs_[sources_[plan.firstSource].buffer];
    }

    float* dst = buffer(plan.scratchBuffer);
    const MixSource& first = sources_[plan.firstSource];
    const float* src = readPtrs_[first.buffer];
    for (std::uint32_t i = 0; i < frames; ++i) {
        dst[i] = src[i] * first.gain;
    }
    for (std::uint32_t s = 1; s < plan.numSources; ++s) {
        const MixSource& mix = sources_[plan.firstSource + s];
        src = readPtrs_[mix.buffer];
        for (std::uint32_t i = 0; i < frames; ++i) {
            dst[i] += src[i] * mix.gain;
        }
    }
    return dst;
}

void CompiledGraph::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const std::uint32_t frames = std::min(ctx.frames, maxBlockFrames_);
    const std::size_t bytes = sizeof(float) * frames;

    // Copy host inputs first: hosts may pass the same buffers for in and out.
    for (std::uint32_t ch = 0; ch < numInputs_; ++ch) {
        float* dst = buffer(firstGraphInputBuffer_ + ch);
        if (ch < in.numChannels && in.channels[ch] != nullptr) {
            std::memcpy(dst, in.channels[ch], bytes);
        } else {
            std::memset(dst, 0, bytes);
        }
    }

    using Clock = std::chrono::steady_clock;
    const ProcessContext nodeCtx{frames, ctx.offline, ctx.tempoBpm};
    for (std::size_t n = 0; n < nodes_.size(); ++n) {
        NodeSlot& slot = nodes_[n];
        for (std::uint32_t k = 0; k < slot.numInputs; ++k) {
            nodeInPtrs_[k] = resolveInput(inputPlans_[slot.firstInputPlan + k], frames);
        }
        for (std::uint32_t k = 0; k < slot.numOutputs; ++k) {
            nodeOutPtrs_[k] = buffer(slot.firstOutputBuffer + k);
        }
        applySidechains(slot, frames);
        const auto started = Clock::now();
        runNode(slot, nodeCtx);
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started).count();
        NodeTelemetry& t = telemetry_[n];
        t.timing.add(static_cast<std::uint64_t>(std::max<std::int64_t>(elapsed, 0)));
        t.input.add(nodeInPtrs_.data(), slot.numInputs, frames);
        t.output.add(nodeOutPtrs_.data(), slot.numOutputs, frames);
        if (isSource_[n] != 0) measurePeak(static_cast<std::uint32_t>(n), frames);
    }

    const std::uint32_t outs = std::min(numOutputs_, out.numChannels);
    for (std::uint32_t ch = 0; ch < outs; ++ch) {
        if (out.channels[ch] == nullptr) {
            continue;
        }
        const float* src = resolveInput(outputPlans_[ch], frames);
        std::memcpy(out.channels[ch], src, bytes);
    }
}

// Fully bypassed nodes do not run; while fading, the node runs and its inputs are mixed in.
void CompiledGraph::runNode(NodeSlot& slot, const ProcessContext& ctx) noexcept {
    const float target = slot.bypassed ? 1.0f : 0.0f;
    if (slot.dry == 1.0f && target == 1.0f) {
        passInputs(slot, ctx.frames);
        return;
    }
    slot.node->process(ctx, ConstAudioBus{nodeInPtrs_.data(), slot.numInputs}, AudioBus{nodeOutPtrs_.data(), slot.numOutputs});
    if (slot.dry != 0.0f || target != 0.0f) mixDry(slot, ctx.frames);
}

// Output k gets input k, cycling when there are more outputs than inputs; silence with no input.
void CompiledGraph::passInputs(const NodeSlot& slot, std::uint32_t frames) noexcept {
    for (std::uint32_t k = 0; k < slot.numOutputs; ++k) {
        if (slot.numInputs == 0) {
            std::memset(nodeOutPtrs_[k], 0, sizeof(float) * frames);
        } else {
            std::memcpy(nodeOutPtrs_[k], nodeInPtrs_[k % slot.numInputs], sizeof(float) * frames);
        }
    }
}

void CompiledGraph::mixDry(NodeSlot& slot, std::uint32_t frames) noexcept {
    const float target = slot.bypassed ? 1.0f : 0.0f;
    float dry = slot.dry;
    for (std::uint32_t k = 0; k < slot.numOutputs; ++k) {
        const float* in = slot.numInputs == 0 ? readPtrs_[kSilenceBuffer] : nodeInPtrs_[k % slot.numInputs];
        float* out = nodeOutPtrs_[k];
        dry = slot.dry;
        for (std::uint32_t i = 0; i < frames; ++i) {
            dry = target > dry ? std::min(target, dry + bypassStep_) : std::max(target, dry - bypassStep_);
            out[i] = out[i] + dry * (in[i] - out[i]);
        }
    }
    slot.dry = dry;
}

// Each route follows its source's latest peak with its own times, then drives its parameter.
void CompiledGraph::applySidechains(NodeSlot& slot, std::uint32_t frames) noexcept {
    const auto& params = slot.node->descriptor().params;
    for (std::uint32_t r = slot.firstRoute; r < slot.firstRoute + slot.numRoutes; ++r) {
        SidechainRoute& route = routes_[r];
        const ParamDescriptor& p = params[route.param];
        route.envelope = sidechainFollow(route.map, route.envelope, static_cast<double>(peaks_[route.source]), frames, sampleRate_);
        const double value = sidechainValue(p, route.map, route.envelope);
        if (value == route.last) continue; // nodes may recompute coefficients on every set
        route.last = value;
        slot.node->setParam(route.param, value);
        routeValues_[r].store(static_cast<float>(value), std::memory_order_relaxed);
    }
}

// Peak of the block across the node's outputs.
void CompiledGraph::measurePeak(std::uint32_t n, std::uint32_t frames) noexcept {
    const NodeSlot& slot = nodes_[n];
    float peak = 0.0f;
    for (std::uint32_t k = 0; k < slot.numOutputs; ++k) {
        const float* x = readPtrs_[slot.firstOutputBuffer + k];
        for (std::uint32_t i = 0; i < frames; ++i) peak = std::max(peak, std::fabs(x[i]));
    }
    peaks_[n] = std::isfinite(peak) ? peak : 0.0f;
}

bool CompiledGraph::isDriven(ParamAddress address) const noexcept {
    const NodeSlot& slot = nodes_[address.nodeIndex];
    for (std::uint32_t r = slot.firstRoute; r < slot.firstRoute + slot.numRoutes; ++r) {
        if (routes_[r].param == address.paramIndex) return true;
    }
    return false;
}

void CompiledGraph::setParam(ParamAddress address, double value) noexcept {
    if (address.nodeIndex >= nodes_.size() || !std::isfinite(value)) {
        return;
    }
    if (address.paramIndex == kBypassParam) {
        nodes_[address.nodeIndex].bypassed = value >= 0.5;
        return;
    }
    if (isDriven(address)) {
        return;
    }
    Node& node = *nodes_[address.nodeIndex].node;
    const auto& params = node.descriptor().params;
    if (address.paramIndex >= params.size()) {
        return;
    }
    const ParamDescriptor& p = params[address.paramIndex];
    node.setParam(address.paramIndex, std::clamp(value, p.minValue, p.maxValue));
}

std::optional<ParamAddress> CompiledGraph::findParam(std::string_view nodeId, std::string_view paramId) const {
    for (std::uint32_t n = 0; n < nodes_.size(); ++n) {
        if (nodes_[n].id != nodeId) {
            continue;
        }
        if (auto p = nodes_[n].node->descriptor().findParam(paramId)) {
            return ParamAddress{n, *p};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::uint32_t> CompiledGraph::findNode(std::string_view nodeId) const {
    for (std::uint32_t n = 0; n < nodes_.size(); ++n) {
        if (nodes_[n].id == nodeId) return n;
    }
    return std::nullopt;
}

const NodeDescriptor& CompiledGraph::nodeDescriptor(std::uint32_t nodeIndex) const {
    if (nodeIndex >= nodes_.size()) {
        throw std::out_of_range("CompiledGraph::nodeDescriptor: index out of range");
    }
    return nodes_[nodeIndex].node->descriptor();
}

const std::string& CompiledGraph::nodeId(std::uint32_t nodeIndex) const {
    if (nodeIndex >= nodes_.size()) {
        throw std::out_of_range("CompiledGraph::nodeId: index out of range");
    }
    return nodes_[nodeIndex].id;
}

NodeReading CompiledGraph::readNode(std::uint32_t nodeIndex) const {
    const NodeDescriptor& d = nodeDescriptor(nodeIndex);
    const Node& node = *nodes_[nodeIndex].node;
    NodeTelemetry& t = telemetry_[nodeIndex];
    NodeReading r{nodes_[nodeIndex].id, d.typeId, t.input.read(), t.output.read(), t.timing.read(), {}, {}, {}, {}, false, 0.0, 0.0, {}, {}};
    const std::size_t count = std::min<std::size_t>(d.meters.size(), kMaxNodeMeters);
    for (std::size_t m = 0; m < count; ++m) {
        r.meterIds.push_back(d.meters[m].id);
        r.meters.push_back(node.meter(static_cast<std::uint32_t>(m)));
    }
    const NodeSlot& slot = nodes_[nodeIndex];
    for (std::uint32_t k = slot.firstRoute; k < slot.firstRoute + slot.numRoutes; ++k) {
        r.modIds.push_back(d.params[routes_[k].param].id);
        r.mods.push_back(routeValues_[k].load(std::memory_order_relaxed));
    }
    if (const Analysis* a = node.analysis()) {
        r.hasAnalysis = true;
        r.bandLoHz = a->loHz;
        r.bandHiHz = a->hiHz;
        r.bands.reserve(Analysis::kBands);
        for (const auto& b : a->bandsDb) r.bands.push_back(b.load(std::memory_order_relaxed));
        for (std::uint32_t m = 0; m < Analysis::kMarks; ++m) {
            const float hz = a->markHz[m].load(std::memory_order_relaxed);
            if (hz > 0.0f) r.marks.emplace_back(hz, a->markDb[m].load(std::memory_order_relaxed));
        }
    }
    return r;
}

} // namespace hep
