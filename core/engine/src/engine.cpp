#include "hep/engine/engine.hpp"
#include "hep/dsp/denormals.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hep {
namespace {

static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<CompiledGraph*>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

} // namespace

Engine::Engine() = default;

Engine::~Engine() {
    std::unique_ptr<CompiledGraph> active(active_);
    std::unique_ptr<CompiledGraph> pending(pending_.exchange(nullptr));
    collectGarbage();
}

// ---------------------------------------------------------------- control --

std::uint64_t Engine::publish(std::unique_ptr<CompiledGraph> graph) {
    if (!graph) {
        return 0;
    }
    collectGarbage(); // keep retired_ drained so the audio thread can always adopt
    const std::uint64_t generation = nextGeneration_++;
    graph->generation_ = generation;
    latency_.store(graph->latencySamples(), std::memory_order_relaxed);
    setTempo(graph->tempoBpm());
    // If the audio thread has not picked up the previous pending graph yet, it
    // never will: we own it again and destroy it here.
    published_ = graph.get();
    std::unique_ptr<CompiledGraph> superseded(pending_.exchange(graph.release(), std::memory_order_acq_rel));
    return generation;
}

bool Engine::setParam(std::uint64_t generation, ParamAddress address, double value) {
    if (generation == 0 || generation >= nextGeneration_ || !std::isfinite(value)) {
        return false; // never published, unknown, or non-finite: reject on the control thread
    }
    if (!params_.push({generation, address, value})) {
        paramQueueFull_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

void Engine::collectGarbage() {
    while (auto graph = retired_.pop()) {
        std::unique_ptr<CompiledGraph> destroy(*graph);
    }
}

EngineStats Engine::stats() const {
    return EngineStats{
        blocks_.load(std::memory_order_relaxed),     swaps_.load(std::memory_order_relaxed),
        nonFinite_.load(std::memory_order_relaxed),  staleParams_.load(std::memory_order_relaxed),
        paramQueueFull_.load(std::memory_order_relaxed),
    };
}

TelemetrySnapshot Engine::readTelemetry() {
    TelemetrySnapshot snap;
    snap.blocksProcessed = blocks_.load(std::memory_order_relaxed);
    snap.nonFiniteSamples = nonFinite_.load(std::memory_order_relaxed);
    if (published_ == nullptr) {
        return snap;
    }
    // published_ is destroyed only after a newer graph replaces it, which
    // happens on this (control) thread: safe to read here.
    snap.generation = published_->generation();
    snap.latencySamples = published_->latencySamples();
    for (std::uint32_t p = 0; p < published_->numInputs() && p < kMaxGraphPorts; ++p) {
        snap.inputs.push_back(inputMeters_[p].read());
    }
    for (std::uint32_t p = 0; p < published_->numOutputs() && p < kMaxGraphPorts; ++p) {
        snap.outputs.push_back(outputMeters_[p].read());
    }
    for (std::uint32_t n = 0; n < published_->nodeCount(); ++n) {
        snap.nodes.push_back(published_->readNode(n));
    }
    return snap;
}

std::uint32_t Engine::latencySamples() const { return latency_.load(std::memory_order_relaxed); }

void Engine::setTempo(double bpm) noexcept {
    if (!std::isfinite(bpm)) return;
    tempo_.store(std::clamp(bpm, kMinTempoBpm, kMaxTempoBpm), std::memory_order_relaxed);
}

double Engine::tempo() const noexcept { return tempo_.load(std::memory_order_relaxed); }

// ------------------------------------------------------------------ audio --

void Engine::adoptPendingGraph() noexcept {
    if (retired_.full()) {
        return; // control thread is not collecting: keep the current graph
    }
    CompiledGraph* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr) {
        return;
    }
    if (active_ != nullptr) {
        retired_.push(active_);
    }
    active_ = next;
    swaps_.fetch_add(1, std::memory_order_relaxed);
}

void Engine::adoptChanges() noexcept {
    adoptPendingGraph();
    applyParamChanges();
}

bool Engine::setParamNow(std::uint64_t generation, ParamAddress address, double value) noexcept {
    if (active_ == nullptr || active_->generation_ != generation || address.nodeIndex >= active_->nodeCount() ||
        !std::isfinite(value)) {
        return false;
    }
    active_->setParam(address, value);
    return true;
}

void Engine::applyParamChanges() noexcept {
    const std::uint64_t current = active_ != nullptr ? active_->generation_ : 0;
    while (const ParamChange* change = params_.front()) {
        if (change->generation > current) {
            break; // addressed to a graph published but not adopted yet: keep it
        }
        if (active_ != nullptr && change->generation == current) {
            active_->setParam(change->address, change->value);
        } else {
            staleParams_.fetch_add(1, std::memory_order_relaxed);
        }
        params_.popFront();
    }
}

void Engine::meterInputs(const float* const* inputs, std::uint32_t numInputs, std::uint32_t frames) noexcept {
    const std::uint32_t n = std::min(numInputs, kMaxGraphPorts);
    for (std::uint32_t ch = 0; ch < n; ++ch) {
        inputMeters_[ch].add(&inputs[ch], 1, frames);
    }
}

void Engine::runGraph(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                      std::uint32_t numOutputs, std::uint32_t frames, bool offline) noexcept {
    const std::uint32_t nIn = std::min(numInputs, kMaxGraphPorts);
    const std::uint32_t nOut = std::min(numOutputs, kMaxGraphPorts);
    const std::uint32_t chunk = active_->maxBlockFrames();
    const double tempo = tempo_.load(std::memory_order_relaxed);

    for (std::uint32_t offset = 0; offset < frames; offset += chunk) {
        const std::uint32_t n = std::min(chunk, frames - offset);
        for (std::uint32_t ch = 0; ch < nIn; ++ch) {
            inScratch_[ch] = inputs[ch] != nullptr ? inputs[ch] + offset : nullptr;
        }
        for (std::uint32_t ch = 0; ch < nOut; ++ch) {
            outScratch_[ch] = outputs[ch] != nullptr ? outputs[ch] + offset : nullptr;
        }
        active_->process(ProcessContext{n, offline, tempo}, ConstAudioBus{inScratch_.data(), nIn},
                         AudioBus{outScratch_.data(), nOut});
    }

    for (std::uint32_t ch = active_->numOutputs(); ch < numOutputs; ++ch) {
        if (outputs[ch] != nullptr) {
            std::memset(outputs[ch], 0, sizeof(float) * frames);
        }
    }
}

void Engine::sanitizeAndMeter(float* const* outputs, std::uint32_t numOutputs, std::uint32_t frames) noexcept {
    std::uint64_t bad = 0;
    for (std::uint32_t ch = 0; ch < numOutputs; ++ch) {
        float* out = outputs[ch];
        if (out == nullptr) {
            continue;
        }
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (!std::isfinite(out[i])) {
                out[i] = 0.0f; // fail safe: never send NaN/Inf to a converter
                ++bad;
            }
        }
        if (ch < kMaxGraphPorts) {
            outputMeters_[ch].add(&outputs[ch], 1, frames);
        }
    }
    if (bad != 0) {
        nonFinite_.fetch_add(bad, std::memory_order_relaxed);
    }
}

void Engine::process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                     std::uint32_t numOutputs, std::uint32_t frames, bool offline) noexcept {
    const dsp::ScopedFlushDenormals ftz;
    adoptPendingGraph();
    applyParamChanges();
    meterInputs(inputs, numInputs, frames); // before processing: buffers may be in-place

    if (active_ == nullptr) {
        for (std::uint32_t ch = 0; ch < numOutputs; ++ch) {
            if (outputs[ch] != nullptr) {
                std::memset(outputs[ch], 0, sizeof(float) * frames);
            }
        }
    } else {
        runGraph(inputs, numInputs, outputs, numOutputs, frames, offline);
        sanitizeAndMeter(outputs, numOutputs, frames);
    }
    blocks_.fetch_add(1, std::memory_order_relaxed);
}

} // namespace hep
