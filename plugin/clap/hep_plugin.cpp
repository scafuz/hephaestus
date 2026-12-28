#include "hep_plugin.hpp"

#include "hep/plugin/editor_bridge.hpp"
#include "plugin_edition.hpp"
#include "plugin_view.hpp"

#include "hep/control/asset_store.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/midi_service.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace hep::plugin {
namespace {

constexpr std::size_t kMaxStateBytes = 16 * 1024 * 1024; // a graph with a 2 MiB "ui" fits many times
// Used when the bundle lost its graphs folder: stereo through a gain block.
constexpr const char* kFallbackGraph = R"({
  "version": 1, "io": { "inputs": 2, "outputs": 2 },
  "nodes": [ { "id": "gain", "type": "hep.gain" } ],
  "connections": [ { "from": "in:0", "to": "gain:0" }, { "from": "in:1", "to": "gain:1" },
                   { "from": "gain:0", "to": "out:0" }, { "from": "gain:1", "to": "out:1" } ]
})";

const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_MULTI_EFFECTS,
                                 CLAP_PLUGIN_FEATURE_DISTORTION, CLAP_PLUGIN_FEATURE_STEREO, nullptr};

const clap_plugin_descriptor_t kDescriptor = {
    CLAP_VERSION_INIT,
    kPluginId,
    kPluginName,
    "Hephaestus",
    "https://github.com/scafuz/hephaestus",
    "",
    "",
    "0.1.0",
    kPluginDescription,
    kFeatures,
};

std::string readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

HepPlugin* self(const clap_plugin_t* p) { return static_cast<HepPlugin*>(p->plugin_data); }

// Nothing may throw into the host: an exception there ends the DAW.
template <typename F>
bool guarded(const char* what, F&& f) noexcept {
    try {
        return f();
    } catch (const std::exception& e) {
        std::cerr << "hephaestus: " << what << " failed: " << e.what() << "\n";
    } catch (...) {
        std::cerr << "hephaestus: " << what << " failed\n";
    }
    return false;
}

// --- audio ports: four stereo buses each way (buses.hpp); the main pair is processed in place ---
std::uint32_t portsCount(const clap_plugin_t*, bool) { return kBusCount; }
bool portsGet(const clap_plugin_t*, std::uint32_t index, bool isInput, clap_audio_port_info_t* info) {
    if (index >= kBusCount) return false;
    info->id = (isInput ? 0 : kBusCount) + index;
    std::snprintf(info->name, sizeof(info->name), "%s", busName(isInput, index).c_str());
    info->flags = index == 0 ? CLAP_AUDIO_PORT_IS_MAIN : 0;
    info->channel_count = kBusChannels;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = index == 0 ? (isInput ? kBusCount : 0) : CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports_t kAudioPorts = {portsCount, portsGet};

} // namespace

const clap_plugin_descriptor_t* HepPlugin::descriptor() { return &kDescriptor; }

HepPlugin::HepPlugin(const clap_host_t* host, std::filesystem::path resources)
    : host_(host), resources_(std::move(resources)) {
    plugin_.desc = &kDescriptor;
    plugin_.plugin_data = this;
    plugin_.init = [](const clap_plugin_t* p) { return self(p)->init(); };
    plugin_.destroy = [](const clap_plugin_t* p) { delete self(p); };
    plugin_.activate = [](const clap_plugin_t* p, double rate, std::uint32_t minFrames, std::uint32_t maxFrames) {
        return guarded("activate", [&] { return self(p)->activate(rate, minFrames, maxFrames); });
    };
    plugin_.deactivate = [](const clap_plugin_t* p) { self(p)->deactivate(); };
    plugin_.start_processing = [](const clap_plugin_t*) { return true; };
    plugin_.stop_processing = [](const clap_plugin_t*) {};
    plugin_.reset = [](const clap_plugin_t*) {};
    plugin_.process = [](const clap_plugin_t* p, const clap_process_t* proc) { return self(p)->process(proc); };
    plugin_.get_extension = [](const clap_plugin_t* p, const char* id) { return self(p)->extension(id); };
    plugin_.on_main_thread = [](const clap_plugin_t* p) { self(p)->onMainThread(); };
}

HepPlugin::~HepPlugin() {
    guiDestroy();
    if (engine_) engine_->deactivate();
}

bool HepPlugin::init() {
    LocalEngineOptions options;
    options.initialGraphJson = readFile(resources_ / "graphs" / desktop::editionInfo(kEdition).startGraph);
    if (options.initialGraphJson.empty()) options.initialGraphJson = kFallbackGraph;
    // The user's library, shared with the desktop apps: the same IRs, NAM models and presets.
    options.assetsDir = control::AssetStore::defaultDirectory();
    options.presetsDir = control::BlockPresetStore::defaultDirectory();
    // The app's library of this edition (rigs or shows): one saved there opens in the DAW, and the other way round.
    options.rigsDir = control::BlockPresetStore::defaultDirectory().parent_path() / desktop::editionInfo(kEdition).libraryDir;
    options.midiFile = control::MidiService::defaultFile().parent_path() / kPluginMidiFile;
    options.hostName = host_ && host_->name ? host_->name : "DAW";
    options.inputs = kMaxPluginChannels; // every bus (buses.hpp)
    options.outputs = kMaxPluginChannels;
    try {
        engine_ = std::make_unique<LocalEngine>(std::move(options));
        engine_->setMacrosChanged([this] { onMacrosChanged(); });
        return true;
    } catch (const std::exception& e) {
        std::cerr << "hephaestus: cannot start the engine: " << e.what() << "\n";
        return false;
    }
}

bool HepPlugin::activate(double sampleRate, std::uint32_t, std::uint32_t maxFrames) {
    const auto outcome = engine_->activate(sampleRate, maxFrames);
    if (!outcome.ok) {
        std::cerr << "hephaestus: cannot run at " << sampleRate << " Hz: " << outcome.message << "\n";
        return false;
    }
    active_ = true;
    const std::uint32_t latency = engine_->latencySamples();
    restartRequestedFor_ = latency;
    if (latency != reportedLatency_.exchange(latency)) {
        // The host asks for it again; allowed while being activated.
        const auto* ext = static_cast<const clap_host_latency_t*>(host_->get_extension(host_, CLAP_EXT_LATENCY));
        if (ext && ext->changed) ext->changed(host_);
    }
    return true;
}

void HepPlugin::deactivate() {
    active_ = false;
    engine_->deactivate();
}

// Frames [from, to) of the block.
void HepPlugin::runAudio(const clap_process_t* p, std::uint32_t from, std::uint32_t to) {
    if (to <= from || p->audio_outputs_count == 0) return;
    // Every bus the host gives, as the graph's ports: In 3-4 is port 3-4 (index 2-3), and so on.
    std::array<BusRef<const float>, kBusCount> inBuses{};
    std::array<BusRef<float>, kBusCount> outBuses{};
    const std::uint32_t nInBuses = std::min(p->audio_inputs_count, kBusCount);
    const std::uint32_t nOutBuses = std::min(p->audio_outputs_count, kBusCount);
    for (std::uint32_t b = 0; b < nInBuses; ++b) inBuses[b] = {p->audio_inputs[b].data32, p->audio_inputs[b].channel_count};
    for (std::uint32_t b = 0; b < nOutBuses; ++b) outBuses[b] = {p->audio_outputs[b].data32, p->audio_outputs[b].channel_count};
    std::array<const float*, kMaxPluginChannels> in{};
    std::array<float*, kMaxPluginChannels> outs{};
    const std::uint32_t nIn = flattenBuses(inBuses.data(), nInBuses, from, in);
    const std::uint32_t nOut = flattenBuses(outBuses.data(), nOutBuses, from, outs);
    engine_->process(in.data(), nIn, outs.data(), nOut, to - from, offline_.load(std::memory_order_relaxed));
}

clap_process_status HepPlugin::process(const clap_process_t* p) {
    engine_->beginBlock();
    if (p->transport != nullptr && (p->transport->flags & CLAP_TRANSPORT_HAS_TEMPO)) {
        engine_->setHostTempo(p->transport->tempo);
    }
    // Automation lands where it belongs in the block: the audio runs up to each event.
    std::uint32_t cursor = 0;
    const std::uint32_t count = p->in_events != nullptr ? p->in_events->size(p->in_events) : 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const clap_event_header_t* event = p->in_events->get(p->in_events, i);
        const std::uint32_t at = std::min(event->time, p->frames_count);
        if (at > cursor) {
            runAudio(p, cursor, at);
            cursor = at;
        }
        applyEvent(event);
    }
    runAudio(p, cursor, p->frames_count);

    // A graph edited from the window may change the latency: the host must restart us to learn it.
    // Asked once per change (the main thread compares with what it already requested).
    const std::uint32_t latency = engine_->latencySamples();
    if (latency != reportedLatency_.load(std::memory_order_relaxed) &&
        latency != restartAskedAudio_.load(std::memory_order_relaxed) && !latencyCallbackPending_.exchange(true)) {
        restartAskedAudio_.store(latency, std::memory_order_relaxed);
        host_->request_callback(host_);
    }
    return CLAP_PROCESS_CONTINUE;
}

void HepPlugin::onMainThread() {
    latencyCallbackPending_ = false;
    requestRestartIfLatencyChanged();
    rescanParams();
}

// Once per new latency: a host that defers or ignores the restart is not asked again and again.
void HepPlugin::requestRestartIfLatencyChanged() {
    const std::uint32_t latency = engine_->latencySamples();
    if (!active_ || latency == reportedLatency_.load() || latency == restartRequestedFor_) return;
    restartRequestedFor_ = latency;
    host_->request_restart(host_);
}

bool HepPlugin::saveState(const clap_ostream_t* stream) {
    const std::string state = engine_->saveState();
    std::size_t written = 0;
    while (written < state.size()) {
        const auto n = stream->write(stream, state.data() + written, state.size() - written);
        if (n <= 0) return false;
        written += static_cast<std::size_t>(n);
    }
    return true;
}

bool HepPlugin::loadState(const clap_istream_t* stream) {
    std::string state;
    std::vector<char> chunk(64 * 1024);
    while (true) {
        const auto n = stream->read(stream, chunk.data(), chunk.size());
        if (n < 0) return false;
        if (n == 0) break;
        state.append(chunk.data(), static_cast<std::size_t>(n));
        if (state.size() > kMaxStateBytes) return false;
    }
    const auto outcome = engine_->loadState(state);
    if (!outcome.ok) {
        std::cerr << "hephaestus: cannot restore the saved state: " << outcome.message << "\n";
        return false;
    }
    requestRestartIfLatencyChanged(); // main thread: no need to wait for the first block
    return true;
}

std::uint32_t HepPlugin::latency() {
    const std::uint32_t latency = engine_->latencySamples();
    reportedLatency_ = latency;
    return latency;
}

bool HepPlugin::setRenderMode(clap_plugin_render_mode mode) {
    offline_ = mode == CLAP_RENDER_OFFLINE;
    return true;
}

const void* HepPlugin::extension(const char* id) {
    static const clap_plugin_state_t state = {
        [](const clap_plugin_t* p, const clap_ostream_t* s) { return guarded("state.save", [&] { return self(p)->saveState(s); }); },
        [](const clap_plugin_t* p, const clap_istream_t* s) { return guarded("state.load", [&] { return self(p)->loadState(s); }); },
    };
    static const clap_plugin_latency_t latency = {[](const clap_plugin_t* p) { return self(p)->latency(); }};
    static const clap_plugin_render_t render = {
        [](const clap_plugin_t*) { return false; },
        [](const clap_plugin_t* p, clap_plugin_render_mode mode) { return self(p)->setRenderMode(mode); },
    };
    const std::string_view name(id);
    if (name == CLAP_EXT_AUDIO_PORTS) return &kAudioPorts;
    if (name == CLAP_EXT_STATE) return &state;
    if (name == CLAP_EXT_LATENCY) return &latency;
    if (name == CLAP_EXT_RENDER) return &render;
    if (name == CLAP_EXT_GUI) return guiExtension();
    if (name == CLAP_EXT_PARAMS) return paramsExtension();
    return nullptr;
}

} // namespace hep::plugin
