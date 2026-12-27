#include "hep/plugin/local_engine.hpp"

#include "hep/audio/io_profile.hpp"
#include "hep/control/device_json.hpp"
#include "hep/control/graph_json.hpp"
#include "hep/control/midi_service.hpp"
#include "hep/control/rig_store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <stdexcept>

namespace hep::plugin {
namespace {

constexpr const char* kPluginUid = "hep.plugin";
constexpr double kInitialRate = 48000.0;
constexpr std::uint32_t kInitialFrames = 512;

std::string describe(const std::vector<Diagnostic>& errors) {
    if (errors.empty()) return "unknown error";
    const auto& e = errors.front();
    return e.path.empty() ? e.message : e.path + ": " + e.message;
}

} // namespace

// The audio side as the protocol sees it: the DAW's stream, which cannot be switched.
class LocalEngine::Host final : public control::AudioHost {
public:
    Host(std::string name, std::uint32_t inputs, std::uint32_t outputs, const control::ControlPlane* const& plane)
        : name_(std::move(name)), inputs_(inputs), outputs_(outputs), plane_(plane) {}

    void setStream(double sampleRate, std::uint32_t frames) {
        sampleRate_ = sampleRate;
        frames_ = frames;
    }
    control::ServerInfo info() const override { return {"plugin", name_, sampleRate_, frames_}; }
    std::string setupJson() const override {
        audio::StreamConfig cfg;
        cfg.device.uid = kPluginUid;
        cfg.device.name = name_;
        cfg.device.transport = "Plugin";
        cfg.sampleRate = sampleRate_;
        cfg.bufferFrames = frames_;
        cfg.inputChannels = cfg.device.inputChannels = inputs_;
        cfg.outputChannels = cfg.device.outputChannels = outputs_;
        const auto& graph = plane_->graph();
        const auto map = audio::buildChannelMap(nullptr, graph.numInputs, graph.numOutputs, inputs_, outputs_);
        return control::streamSetupToJson(cfg, *map.map, {}, -1);
    }
    std::string devicesJson() override { return R"({"devices":[],"current":"hep.plugin","currentInput":"hep.plugin"})"; }
    control::AudioSwitch select(const control::AudioRequest&) override {
        return {false, "unsupported", "a plugin uses the audio of its host", {}, false};
    }

private:
    std::string name_;
    std::uint32_t inputs_;
    std::uint32_t outputs_;
    const control::ControlPlane* const& plane_; // owned by the engine, built after the host
    double sampleRate_ = kInitialRate;
    std::uint32_t frames_ = kInitialFrames;
};

LocalEngine::LocalEngine(LocalEngineOptions options)
    : options_(std::move(options)), registry_(NodeRegistry::withBuiltins()), engine_(std::make_unique<Engine>()) {
    options_.inputs = std::clamp<std::uint32_t>(options_.inputs, 1, kMaxPluginChannels);
    options_.outputs = std::clamp<std::uint32_t>(options_.outputs, 1, kMaxPluginChannels);
    auto parsed = control::parseGraphJson(options_.initialGraphJson);
    if (!parsed.graph) throw std::invalid_argument("initial graph: " + describe(parsed.errors));
    if (!options_.assetsDir.empty()) assets_ = std::make_unique<control::AssetStore>(options_.assetsDir);
    if (!options_.presetsDir.empty()) presets_ = std::make_unique<control::BlockPresetStore>(options_.presetsDir);

    host_ = std::make_unique<Host>(options_.hostName, options_.inputs, options_.outputs, planePtr_);
    plane_ = std::make_unique<control::ControlPlane>(*engine_, registry_, PrepareSpec{kInitialRate, kInitialFrames},
                                                     assets_.get());
    planePtr_ = plane_.get();
    const auto loaded = plane_->load(*parsed.graph);
    if (!loaded.ok) throw std::invalid_argument("initial graph: " + describe(loaded.errors));
    handler_ = std::make_unique<control::ProtocolHandler>(*plane_, registry_, telemetry_, *host_, presets_.get());
    if (!options_.rigsDir.empty() && !options_.midiFile.empty()) {
        rigs_ = std::make_unique<control::RigStore>(options_.rigsDir);
        midi_ = std::make_unique<control::MidiService>(*plane_, options_.midiFile);
        handler_->attachMidi(midi_.get(), rigs_.get());
    }
    rebuildMacroTable();
}

LocalEngine::~LocalEngine() {
    // The audio side has stopped (the host deactivated us before destroying).
    freeMacroTables();
}

void LocalEngine::setListener(Listener listener) {
    std::lock_guard lock(listenerMutex_);
    listener_ = std::move(listener);
}

void LocalEngine::notify(const std::vector<std::string>& messages) {
    std::lock_guard lock(listenerMutex_);
    try {
        if (listener_) listener_(messages);
    } catch (const std::exception&) {
        // The clients miss one update; the next welcome or graph message brings them back in step.
    }
}

Outcome LocalEngine::activate(double sampleRate, std::uint32_t maxFrames) {
    if (!(sampleRate > 0.0) || maxFrames == 0) return {false, "invalid sample rate or block size"};
    try {
        std::vector<std::string> changed;
        {
            std::lock_guard lock(mutex_);
            const auto prepared = plane_->prepare(PrepareSpec{sampleRate, maxFrames});
            if (!prepared.ok) return {false, describe(prepared.errors)};
            if (midi_) midi_->graphChanged();
            rebuildIfGraphChanged();
            host_->setStream(sampleRate, maxFrames);
            maxFrames_ = maxFrames;
            scratch_.assign(static_cast<std::size_t>(options_.inputs) * maxFrames, 0.0f);
            active_.store(true, std::memory_order_release);
            changed = handler_->audioChanged();
        }
        notify(changed);
        return {true, {}};
    } catch (const std::exception& e) {
        return {false, e.what()};
    }
}

void LocalEngine::deactivate() { active_.store(false, std::memory_order_release); }

std::string LocalEngine::saveState() {
    std::vector<std::string> changed;
    nlohmann::json state;
    {
        std::lock_guard lock(mutex_);
        syncMacros(changed); // the document holds what the host automated
        state["format"] = kStateFormat;
        state["version"] = kStateVersion;
        state["graph"] = nlohmann::json::parse(control::graphToJson(plane_->graph(), -1));
        macrosToState(state);
    }
    notify(changed);
    return state.dump();
}

// Comes from a project file: anything may be in it, and nothing may throw to the host.
Outcome LocalEngine::loadState(std::string_view text) {
    try {
        const auto state = nlohmann::json::parse(text, nullptr, false);
        if (state.is_discarded() || !state.is_object()) return {false, "the state is not a JSON object"};
        const auto format = state.find("format");
        if (format == state.end() || !format->is_string() || *format != kStateFormat) {
            return {false, "not a Hephaestus plugin state"};
        }
        const auto version = state.find("version");
        if (version == state.end() || !version->is_number_integer() || *version != kStateVersion) {
            return {false, "unsupported state version"};
        }
        const auto graph = state.find("graph");
        if (graph == state.end() || !graph->is_object()) return {false, "the state has no graph"};
        auto parsed = control::parseGraphJson(graph->dump());
        if (!parsed.graph) return {false, describe(parsed.errors)};
        std::vector<std::string> changed;
        {
            std::lock_guard lock(mutex_);
            if (const auto error = macrosFromState(state, false); !error.empty()) return {false, "macros: " + error};
            const auto loaded = plane_->load(*parsed.graph);
            if (!loaded.ok) return {false, describe(loaded.errors)};
            if (midi_) midi_->graphChanged(); // mappings follow the new nodes, as after graph.load
            macrosFromState(state, true);
            macroDirty_ = 0; // the graph already holds what the macros did
            rebuildMacroTable();
            changed = {handler_->graphMessage(), macrosMessage()};
        }
        notify(changed);
        macrosChangedNow();
        return {true, {}};
    } catch (const std::exception& e) {
        return {false, e.what()};
    }
}

std::uint32_t LocalEngine::latencySamples() const { return engine_->latencySamples(); }

std::vector<std::string> LocalEngine::welcome() {
    std::lock_guard lock(mutex_);
    auto messages = handler_->welcome();
    messages.push_back(macrosMessage());
    return messages;
}

namespace {
// Only macro.* messages are parsed twice; an asset upload is never looked into.
bool isMacroMessage(std::string_view message) {
    constexpr std::size_t kHead = 256;
    return message.substr(0, kHead).find("\"macro.") != std::string_view::npos;
}
} // namespace

control::ProtocolHandler::Outgoing LocalEngine::handle(std::string_view message) {
    control::ProtocolHandler::Outgoing out;
    bool macros = false;
    {
        std::lock_guard lock(mutex_);
        if (isMacroMessage(message)) {
            const auto type = nlohmann::json::parse(message, nullptr, false);
            macros = type.is_object() && type.value("type", "").rfind("macro.", 0) == 0;
        }
        out = macros ? handleMacro(message) : handler_->handle(message);
        rebuildIfGraphChanged(); // graph.load, rig.load...
    }
    if (macros && !out.broadcast.empty()) macrosChangedNow();
    return out;
}

std::string LocalEngine::telemetry(double nowMs) {
    std::vector<std::string> changed;
    std::string message;
    {
        std::lock_guard lock(mutex_);
        syncMacros(changed);
        message = telemetryLocked(nowMs);
    }
    notify(changed);
    return message;
}

std::string LocalEngine::telemetryLocked(double nowMs) {
    engine_->collectGarbage();
    const auto info = host_->info();
    control::HostStatus status;
    status.running = active();
    status.sampleRate = info.sampleRate;
    status.bufferFrames = info.bufferFrames;
    status.callbacks = callbacks_.load(std::memory_order_relaxed);
    status.maxCallbackUs = static_cast<double>(maxCallbackNs_.exchange(0, std::memory_order_relaxed)) / 1000.0;
    return telemetry_.update(engine_->readTelemetry(), status, nowMs);
}

void LocalEngine::process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                          std::uint32_t numOutputs, std::uint32_t frames, bool offline) noexcept {
    if (!active()) {
        for (std::uint32_t ch = 0; ch < numOutputs; ++ch) {
            if (outputs[ch] != nullptr) std::memset(outputs[ch], 0, sizeof(float) * frames);
        }
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    beginBlock();
    for (std::uint32_t offset = 0; offset < frames; offset += maxFrames_) {
        processChunk(inputs, numInputs, outputs, numOutputs, offset, std::min(maxFrames_, frames - offset), offline);
    }
    const auto ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
    callbacks_.fetch_add(1, std::memory_order_relaxed);
    if (ns > maxCallbackNs_.load(std::memory_order_relaxed)) maxCallbackNs_.store(ns, std::memory_order_relaxed);
}

void LocalEngine::processChunk(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                               std::uint32_t numOutputs, std::uint32_t offset, std::uint32_t frames,
                               bool offline) noexcept {
    const std::uint32_t nIn = std::min(numInputs, options_.inputs);
    const std::uint32_t nOut = std::min(numOutputs, kMaxPluginChannels);
    std::array<const float*, kMaxPluginChannels> in{};
    std::array<float*, kMaxPluginChannels> out{};
    for (std::uint32_t ch = 0; ch < nIn; ++ch) {
        float* copy = scratch_.data() + static_cast<std::size_t>(ch) * maxFrames_;
        if (inputs[ch] != nullptr) {
            std::memcpy(copy, inputs[ch] + offset, sizeof(float) * frames);
        } else {
            std::memset(copy, 0, sizeof(float) * frames);
        }
        in[ch] = copy;
    }
    for (std::uint32_t ch = 0; ch < nOut; ++ch) out[ch] = outputs[ch] != nullptr ? outputs[ch] + offset : nullptr;
    engine_->process(in.data(), nIn, out.data(), nOut, frames, offline);
}

} // namespace hep::plugin
