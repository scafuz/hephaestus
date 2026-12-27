#pragma once

// The audio side of `dsp-cli serve`: owns the running stream (a real device,
// a device playing a file into the inputs, or a simulation) and switches it
// while serving, on request (device.select) or when the device goes away.

#include "cli_common.hpp"

#include "hep/audio_systems/audio_systems.hpp"
#include "hep/control/audio_host.hpp"
#include "hep/control/audio_memory.hpp"
#include "hep/control/protocol.hpp"
#include "hep/control/telemetry_json.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hep::cli {

inline constexpr const char* kSimulationUid = "hep.sim";

// One running stream. Created before the graph is compiled for it (the device
// decides the real rate and buffer size), started after.
class Backend {
public:
    virtual ~Backend() = default;
    virtual PrepareSpec spec() const = 0;
    virtual control::ServerInfo info() const = 0;
    virtual std::string uid() const = 0;      // the device providing the outputs
    virtual std::string inputUid() const = 0; // the device providing the inputs ("" = a file)
    virtual std::string setupJson() const = 0;
    virtual std::vector<Diagnostic> notes() const = 0; // adaptations made when it was opened
    virtual void start() = 0; // throws std::runtime_error
    virtual void stop() = 0;
    virtual control::HostStatus status() = 0;
    virtual const char* failure() { return nullptr; } // non-null: the stream is dead
};

class ServeHost final : public control::AudioHost {
public:
    // Opens what the command line asks for (--sim, --play, --device,
    // --input-device, --sr, --block); a live request that cannot be met falls back to simulation.
    // Throws std::runtime_error when not even that can start.
    ServeHost(const Args& args, Engine& engine, const GraphDesc& graph);
    ~ServeHost() override;
    ServeHost(const ServeHost&) = delete;
    ServeHost& operator=(const ServeHost&) = delete;

    // The plane recompiles the graph whenever the stream changes. Must outlive this host.
    void attach(control::ControlPlane& plane) { plane_ = &plane; }
    PrepareSpec spec() const { return backend_->spec(); }
    void start() { backend_->start(); }
    void stop() { backend_->stop(); }
    control::HostStatus status() { return backend_->status(); }

    // Invariant: after construction and after every call, a backend exists (the
    // simulation at worst).

    // After a device failure (unplugged, rate changed elsewhere): reopens the
    // device at its new rate, or falls back to simulation. True if the stream
    // changed (clients must be told); false if nothing was wrong.
    bool recover();

    control::ServerInfo info() const override { return backend_->info(); }
    std::string setupJson() const override { return backend_->setupJson(); }
    std::string devicesJson() override;
    // The real devices of every audio system in use (no simulation): what the unit has.
    std::vector<audio::DeviceInfo> hardwareDevices();
    bool canPairDevices() const;
    control::AudioSwitch select(const control::AudioRequest& request) override;

private:
    struct Opened {
        std::unique_ptr<Backend> backend;
        std::vector<Diagnostic> errors;
    };
    Opened open(const control::AudioRequest& request, bool fromCommandLine, std::vector<Diagnostic> notes);
    Opened openSimulation(const control::AudioRequest& request, std::vector<Diagnostic> notes);
    Opened openLive(const control::AudioRequest& request, bool fromCommandLine, std::vector<Diagnostic> notes);
    // Publishes the graph for the new stream and starts it. Empty on success,
    // else why it could not start (the backend is then dropped).
    std::string adopt(std::unique_ptr<Backend> backend, const control::AudioRequest& request, bool fromCommandLine);
    // Last resort: the simulation, like `like` (rate, buffer). Never leaves backend_ empty.
    void runSimulation(const control::AudioRequest& like, std::vector<Diagnostic> notes);
    // The audio systems devices come from: the --driver one, else all of them (ASIO before WASAPI).
    std::vector<audio::AudioSystem*> liveSystems() const;
    // The system that lists `uid` (from the last device list, else asked again); nullptr if none.
    audio::AudioSystem* ownerOf(const std::string& uid);
    std::uint32_t graphInputs() const;
    std::uint32_t graphOutputs() const;
    // The request to open at start: the command line's, else the last setup the user chose.
    control::AudioRequest startRequest(const Args& args, bool& remembered) const;
    // A device chosen in the UI without rate and buffer gets the setup it had last time.
    control::AudioRequest withRemembered(control::AudioRequest request) const;
    void remember(const control::AudioRequest& request);

    Args args_;
    control::AudioMemory memory_; // --audio-settings (default <config>/audio.json)
    Engine& engine_;
    GraphDesc initialGraph_;
    control::ControlPlane* plane_ = nullptr;
    audio_systems::Systems systems_;
    audio::AudioSystem* system_ = nullptr; // --driver, else the platform's first; nullptr: simulation only
    std::map<std::string, audio::AudioSystem*> owners_; // device uid → its system, from the last device list
    std::unique_ptr<Backend> backend_;
    control::AudioRequest current_;
    bool currentFromCommandLine_ = true; // --map / --strict-sr apply to the stream named on the command line
    struct LoopFile;
    std::unique_ptr<LoopFile> loop_; // --play: the file played into the inputs
};

} // namespace hep::cli
