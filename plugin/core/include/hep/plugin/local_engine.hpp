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

#include "hep/plugin/buses.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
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

// Host parameters: macro slots the DAW automates. Each drives block parameters
// (over a range of the knob's travel, 0..127 as in MIDI mappings) or bypasses
// (on from half way). Assigned through the protocol (macro.set) or the state.
inline constexpr std::uint32_t kMacroSlots = 16;
inline constexpr std::size_t kMaxMacroTargets = 32;
inline constexpr std::size_t kMaxMacroNameBytes = 64;

struct MacroTarget {
    bool bypass = false; // the node's bypass instead of a parameter
    std::string node;
    std::string param;   // empty for a bypass
    double rangeLo = 0.0;   // travel 0..127 at macro 0
    double rangeHi = 127.0; // and at macro 1; lo > hi inverts
};

struct MacroSlot {
    std::string name; // empty: "Macro <n>"
    std::vector<MacroTarget> targets;
};

struct MacroTable; // resolved against the current graph (local_engine_macros.cpp)

struct LocalEngineOptions {
    std::string initialGraphJson;     // used until a state is loaded; must be a valid graph
    std::filesystem::path assetsDir;  // IR and NAM files; empty = none (graphs citing files fail)
    std::filesystem::path presetsDir; // block presets; empty = none
    std::filesystem::path rigsDir;    // the rig library (shared with the RIG app); empty = rig.* unavailable
    std::filesystem::path midiFile;   // MIDI mappings of the plugin; needed with rigsDir
    std::string hostName = "DAW";     // shown in hello.device
    std::uint32_t inputs = 2;         // channels the host passes to process() (the buses' ports, buses.hpp)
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

    // --- macros (host parameters) -----------------------------------------
    // Any non-audio thread. Targets need not exist in the graph now: missing ones are ignored.
    Outcome setMacro(std::uint32_t index, MacroSlot slot);
    MacroSlot macro(std::uint32_t index) const;
    double macroValue(std::uint32_t index) const noexcept; // 0..1
    // Called (outside the lock) when slots change: the plugin tells the host the new names.
    void setMacrosChanged(std::function<void()> callback);

    // --- any non-audio thread: the UI protocol -----------------------------
    std::vector<std::string> welcome();
    control::ProtocolHandler::Outgoing handle(std::string_view message);
    // The telemetry message (call at ~15 Hz); also frees retired graphs.
    std::string telemetry(double nowMs);

    // --- audio thread -----------------------------------------------------
    // Before applying host automation in a block: adopts the current graph and macro table.
    void beginBlock() noexcept;
    // Host automation, 0..1, applied at once (also from the main thread while inactive).
    void setMacroValue(std::uint32_t index, double normalized) noexcept;
    // The DAW transport's tempo; synced tempo parameters follow it. Clamped to 30..300 BPM.
    void setHostTempo(double bpm) noexcept;
    // Inputs and outputs may share buffers. Silence while inactive.
    void process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs, std::uint32_t numOutputs,
                 std::uint32_t frames, bool offline) noexcept;

private:
    class Host;

    void notify(const std::vector<std::string>& messages);
    void macrosChangedNow();
    std::string telemetryLocked(double nowMs);
    // With mutex_ held.
    void rebuildMacroTable();
    void rebuildIfGraphChanged();
    void syncMacros(std::vector<std::string>& messages);
    std::string macrosMessage() const;
    control::ProtocolHandler::Outgoing handleMacro(std::string_view message);
    void macrosToState(nlohmann::json& state) const;
    std::string macrosFromState(const nlohmann::json& state, bool apply); // apply=false: only checks
    void collectMacroTables();
    void freeMacroTables() noexcept;
    void adoptMacroTable() noexcept;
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

    // Macros: slots and the generation they were resolved for (mutex_), values (atomic).
    std::array<MacroSlot, kMacroSlots> macros_;
    std::uint64_t macroGeneration_ = 0;
    std::array<std::atomic<double>, kMacroSlots> macroValues_{};
    std::atomic<std::uint32_t> macroDirty_{0}; // one bit per slot moved by the host
    std::atomic<double> hostTempo_{0.0};        // last tempo from the host, 0 = none
    std::atomic<bool> tempoDirty_{false};
    std::mutex macrosChangedMutex_;
    std::function<void()> macrosChanged_;
    // The resolved table: built by the control side, adopted by the audio side.
    std::atomic<MacroTable*> pendingTable_{nullptr};
    std::atomic<MacroTable*> retiredTable_{nullptr};
    MacroTable* activeTable_ = nullptr; // audio side
    std::atomic<std::uint64_t> maxCallbackNs_{0};
};

} // namespace hep::plugin
