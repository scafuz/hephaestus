#pragma once

// The engine inside a plugin, local mode (ADR-0006 §5): no audio device, the DAW
// drives the audio through process(), and the state saved in the DAW project is
// the graph document. Independent of CLAP, VST3 or AU, so it is tested on its own.
//
// Threads:
//  - audio thread: process() only, lock-free;
//  - every other call is serialised internally, so the host's main thread and the
//    UI's control thread may both call in. activate() and deactivate() must not
//    overlap process() (the plugin formats guarantee it).

#include "hep/control/protocol.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {
class MidiService;
class RigStore;
} // namespace hep::control

namespace hep::plugin {

// Identifies the state document; `version` changes only with an incompatible layout.
inline constexpr const char* kStateFormat = "hephaestus.plugin";
inline constexpr int kStateVersion = 1;
inline constexpr std::uint32_t kMaxPluginChannels = 8;

struct LocalEngineOptions {
    std::string initialGraphJson;     // used until a state is loaded; must be a valid graph
    std::filesystem::path assetsDir;  // IR and NAM files; empty = none (graphs citing files fail)
    std::filesystem::path presetsDir; // block presets; empty = none
    std::filesystem::path rigsDir;    // the rig library (shared with the RIG app); empty = rig.* unavailable
    std::filesystem::path midiFile;   // MIDI mappings of the plugin; needed with rigsDir
    std::string hostName = "DAW";     // shown in hello.device
    std::uint32_t inputs = 2;         // channels the host passes to process()
    std::uint32_t outputs = 2;
};

struct Outcome {
    bool ok = false;
    std::string message; // why it failed, for the host's log or the UI
};

class LocalEngine {
public:
    // Throws std::invalid_argument when the initial graph does not parse or compile.
    explicit LocalEngine(LocalEngineOptions options);
    ~LocalEngine();
    LocalEngine(const LocalEngine&) = delete;
    LocalEngine& operator=(const LocalEngine&) = delete;

    // Receives what every UI client must get when the engine changes outside the
    // protocol (a new stream, a loaded state). Called outside the internal lock.
    using Listener = std::function<void(const std::vector<std::string>&)>;
    void setListener(Listener listener);

    // --- host main thread, never while process() runs --------------------
    Outcome activate(double sampleRate, std::uint32_t maxFrames);
    void deactivate();
    bool active() const noexcept { return active_.load(std::memory_order_acquire); }

    std::string saveState();
    // On failure nothing changes.
    Outcome loadState(std::string_view state);
    std::uint32_t latencySamples() const;

    // --- any non-audio thread: the UI protocol -----------------------------
    std::vector<std::string> welcome();
    control::ProtocolHandler::Outgoing handle(std::string_view message);
    // The telemetry message (call at ~15 Hz); also frees retired graphs.
    std::string telemetry(double nowMs);

    // --- audio thread -----------------------------------------------------
    // Inputs and outputs may share buffers. Silence while inactive.
    void process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs, std::uint32_t numOutputs,
                 std::uint32_t frames, bool offline) noexcept;

private:
    class Host;

    void notify(const std::vector<std::string>& messages);
    void processChunk(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                      std::uint32_t numOutputs, std::uint32_t offset, std::uint32_t frames, bool offline) noexcept;

    LocalEngineOptions options_;
    NodeRegistry registry_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<control::AssetStore> assets_;
    std::unique_ptr<control::BlockPresetStore> presets_;
    const control::ControlPlane* planePtr_ = nullptr; // the host reads the graph's ports through it
    std::unique_ptr<Host> host_;
    std::unique_ptr<control::ControlPlane> plane_;
    control::TelemetryAggregator telemetry_;
    std::unique_ptr<control::MidiService> midi_;
    std::unique_ptr<control::RigStore> rigs_;
    std::unique_ptr<control::ProtocolHandler> handler_;

    mutable std::mutex mutex_; // everything above except the engine's audio side
    std::mutex listenerMutex_;
    Listener listener_;

    // Audio side: sized by activate(), read by process().
    std::atomic<bool> active_{false};
    std::uint32_t maxFrames_ = 0;
    std::vector<float> scratch_; // a copy of the inputs: hosts may process in place
    std::atomic<std::uint64_t> callbacks_{0};
    std::atomic<std::uint64_t> maxCallbackNs_{0};
};

} // namespace hep::plugin
