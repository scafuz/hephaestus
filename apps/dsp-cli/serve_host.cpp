#include "serve_host.hpp"

#include "live_support.hpp"
#include "sim_driver.hpp"

#include "hep/control/device_json.hpp"
#include "hep/dsp/resample.hpp"
#include "hep/offline/wav_io.hpp"


#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace hep::cli {
namespace {

using Severity = Diagnostic::Severity;

constexpr double kSimulationRate = 48000.0;
constexpr std::uint32_t kLiveFrames = 32;
constexpr std::uint32_t kPlayFrames = 256; // the inputs come from a file: latency does not matter
constexpr std::uint32_t kSimMinFrames = 16;
constexpr std::uint32_t kSimMaxFrames = 4096;
constexpr double kSimMinRate = 8000.0;
constexpr double kSimMaxRate = 192000.0;

class SimBackend final : public Backend {
public:
    SimBackend(Engine& engine, std::uint32_t inputs, std::uint32_t outputs, double sampleRate, std::uint32_t frames,
               std::vector<Diagnostic> notes)
        : sampleRate_(sampleRate), frames_(frames), inputs_(inputs), outputs_(outputs), notes_(std::move(notes)),
          driver_(engine, inputs, outputs, sampleRate, frames) {}
    PrepareSpec spec() const override { return {sampleRate_, frames_}; }
    control::ServerInfo info() const override { return {"sim", "Simulation", sampleRate_, frames_}; }
    std::string uid() const override { return kSimulationUid; }
    std::string inputUid() const override { return kSimulationUid; }
    // A virtual device with exactly the graph's ports, auto-mapped: same names as on real hardware.
    std::string setupJson() const override {
        audio::StreamConfig cfg;
        cfg.device.uid = kSimulationUid;
        cfg.device.name = "Simulation";
        cfg.device.transport = "Simulation";
        cfg.sampleRate = sampleRate_;
        cfg.bufferFrames = frames_;
        cfg.inputChannels = cfg.device.inputChannels = inputs_;
        cfg.outputChannels = cfg.device.outputChannels = outputs_;
        const auto map = audio::buildChannelMap(nullptr, inputs_, outputs_, inputs_, outputs_);
        return control::streamSetupToJson(cfg, *map.map, notes_, -1);
    }
    std::vector<Diagnostic> notes() const override { return notes_; }
    void start() override { driver_.start(); }
    void stop() override { driver_.stop(); }
    control::HostStatus status() override { return driver_.status(); }

private:
    double sampleRate_;
    std::uint32_t frames_;
    std::uint32_t inputs_;
    std::uint32_t outputs_;
    std::vector<Diagnostic> notes_;
    SimDriver driver_;
};

class LiveBackend final : public Backend {
public:
    // loop: optional input channels played instead of the device inputs ("play" mode).
    LiveBackend(audio::AudioSystem& system, Engine& engine, Setup setup, std::vector<std::vector<float>> loop)
        : setup_(std::move(setup)), host_(engine), opened_(system.openStream(setup_.config, host_)),
          stream_(*opened_), playing_(!loop.empty()) {
        if (playing_) {
            player_.load(std::move(loop), stream_.maxFrames());
            host_.setPlayer(&player_);
        }
    }
    PrepareSpec spec() const override { return {setup_.config.sampleRate, stream_.bufferFrames()}; }
    control::ServerInfo info() const override {
        return {playing_ ? "play" : "live", setup_.config.device.name, setup_.config.sampleRate, stream_.bufferFrames()};
    }
    std::string uid() const override { return setup_.pair ? setup_.pair->outputUid() : setup_.config.device.uid; }
    std::string inputUid() const override {
        if (playing_) return {};
        return setup_.pair ? setup_.pair->inputUid() : setup_.config.device.uid;
    }
    std::string setupJson() const override {
        audio::StreamConfig actual = setup_.config;
        actual.bufferFrames = stream_.bufferFrames();
        return control::streamSetupToJson(actual, setup_.map, setup_.notes, -1);
    }
    std::vector<Diagnostic> notes() const override { return setup_.notes; }
    void start() override {
        const auto& c = setup_.config;
        host_.prepare(setup_.map, c.inputChannels, c.outputChannels, stream_.maxFrames(), c.sampleRate);
        stream_.start();
    }
    void stop() override { stream_.stop(); }
    control::HostStatus status() override {
        last_ = stream_.status();
        return {true, setup_.config.sampleRate, stream_.bufferFrames(), last_.callbacks, last_.overloads, last_.maxCallbackUs};
    }
    const char* failure() override {
        const char* reason = audio::streamFailure(last_);
        return reason == audio::kOversizedBuffer ? nullptr : reason; // a glitch, not a dead stream
    }

private:
    Setup setup_;
    LiveHost host_;
    std::unique_ptr<audio::AudioStream> opened_;
    audio::AudioStream& stream_;
    audio::LoopPlayer player_;
    bool playing_ = false;
    audio::StreamStatus last_{};
};

// The simulation as one more device in the list: any rate, any buffer.
audio::DeviceInfo simulationDevice(std::uint32_t inputs, std::uint32_t outputs, const control::ServerInfo& running) {
    audio::DeviceInfo d;
    d.uid = kSimulationUid;
    d.name = "Simulation";
    d.transport = "Simulation";
    d.inputChannels = inputs;
    d.outputChannels = outputs;
    d.sampleRates = {{kSimMinRate, kSimMaxRate}};
    d.minBufferFrames = kSimMinFrames;
    d.maxBufferFrames = kSimMaxFrames;
    if (running.mode == "sim") {
        d.currentSampleRate = running.sampleRate;
        d.currentBufferFrames = running.bufferFrames;
    }
    return d;
}

std::string modeText(const control::ServerInfo& i) {
    return i.mode + " " + (i.device.empty() ? "" : i.device + " ") + std::to_string(static_cast<long>(i.sampleRate)) +
           " Hz / " + std::to_string(i.bufferFrames) + " frames";
}

} // namespace

// --play: the file, and the copy resampled for the running rate.
struct ServeHost::LoopFile {
    std::string path;
    offline::AudioFile file;

    std::vector<std::vector<float>> channelsAt(double rate, std::uint32_t inputs) const {
        std::vector<std::vector<float>> out(file.channels.begin(),
                                            file.channels.begin() + std::min<std::size_t>(file.numChannels(), inputs));
        if (std::fabs(rate - file.sampleRate) >= 0.5) {
            std::cerr << "serve: converting " << path << " from " << file.sampleRate << " to " << rate << " Hz\n";
            for (auto& ch : out) ch = dsp::resampleOffline(ch, file.sampleRate, rate);
        }
        return out;
    }
};

ServeHost::ServeHost(const Args& args, Engine& engine, const GraphDesc& graph)
    : args_(args), memory_(args.text("audio-settings", control::AudioMemory::defaultFile().string())), engine_(engine), initialGraph_(graph), systems_(audio_systems::create()),
      system_(audio_systems::find(systems_, args.text("driver", ""))) {
    if (system_ == nullptr && !systems_.empty()) throw std::invalid_argument("unknown --driver '" + args.text("driver", "") + "'");
    if (args.has("play")) {
        loop_ = std::make_unique<LoopFile>(LoopFile{args.text("play", ""), offline::readWav(args.text("play", ""))});
        if (loop_->file.numFrames() == 0) throw std::runtime_error(loop_->path + ": no audio");
    }
    bool remembered = false;
    control::AudioRequest request = startRequest(args, remembered);
    Opened opened = open(request, !remembered, {});
    if (!opened.backend && remembered) { // the interface used last time is not here: choose automatically
        std::cerr << "serve: the last audio device is not available, choosing one\n";
        request = {"", args.number("sr", 0.0), args.uint("block", 0, 0, 8192), ""};
        opened = open(request, true, {});
    }
    if (!opened.backend && request.device != kSimulationUid) {
        std::cerr << "serve: no usable audio device, running simulated: choose one in the editor (Audio)\n";
        std::vector<Diagnostic> notes;
        for (const auto& e : opened.errors) notes.push_back({Severity::Warning, e.path, "live audio unavailable: " + e.message});
        request.device = kSimulationUid;
        request.inputDevice.clear();
        opened = openSimulation(request, std::move(notes));
    }
    if (!opened.backend) throw std::runtime_error("cannot start audio");
    backend_ = std::move(opened.backend);
    current_ = request;
    current_.bufferFrames = backend_->spec().maxBlockFrames;
}

control::AudioRequest ServeHost::startRequest(const Args& args, bool& remembered) const {
    control::AudioRequest request{args.text("device", ""), args.number("sr", 0.0), args.uint("block", 0, 0, 8192),
                                  args.text("input-device", "")};
    remembered = false;
    if (args.text("sim", "no") != "no") {
        request.device = kSimulationUid;
        return request;
    }
    if (!request.device.empty() || args.has("play")) return request;
    const auto last = memory_.last();
    if (!last) return request;
    remembered = true;
    return {last->device, request.sampleRate > 0.0 ? request.sampleRate : last->sampleRate,
            request.bufferFrames > 0 ? request.bufferFrames : last->bufferFrames, last->inputDevice};
}

control::AudioRequest ServeHost::withRemembered(control::AudioRequest request) const {
    if (request.sampleRate > 0.0 || request.bufferFrames > 0) return request;
    const auto saved = memory_.forDevice(request.device);
    if (!saved || saved->inputDevice != request.inputDevice) return request;
    request.sampleRate = saved->sampleRate;
    request.bufferFrames = saved->bufferFrames;
    return request;
}

// The simulation and a file playing into the inputs are never remembered: a
// restart with the interface plugged in must not open them instead.
void ServeHost::remember(const control::AudioRequest& request) {
    if (request.device == kSimulationUid || loop_ != nullptr) return;
    const auto spec = backend_->spec();
    if (!memory_.remember({request.device, request.inputDevice, spec.sampleRate, spec.maxBlockFrames})) {
        std::cerr << "serve: could not save the audio setup\n";
    }
}

ServeHost::~ServeHost() {
    if (backend_) backend_->stop(); // before anything the engine uses goes away
}

std::uint32_t ServeHost::graphInputs() const { return plane_ ? plane_->graph().numInputs : initialGraph_.numInputs; }
std::uint32_t ServeHost::graphOutputs() const { return plane_ ? plane_->graph().numOutputs : initialGraph_.numOutputs; }

ServeHost::Opened ServeHost::open(const control::AudioRequest& request, bool fromCommandLine,
                                  std::vector<Diagnostic> notes) {
    if (request.device == kSimulationUid) return openSimulation(request, std::move(notes));
    return openLive(request, fromCommandLine, std::move(notes));
}

ServeHost::Opened ServeHost::openSimulation(const control::AudioRequest& request, std::vector<Diagnostic> notes) {
    const double rate = std::clamp(request.sampleRate > 0.0 ? request.sampleRate : kSimulationRate, kSimMinRate, kSimMaxRate);
    const std::uint32_t frames = std::clamp(request.bufferFrames > 0 ? request.bufferFrames : kLiveFrames, kSimMinFrames, kSimMaxFrames);
    return {std::make_unique<SimBackend>(engine_, graphInputs(), graphOutputs(), rate, frames, std::move(notes)), {}};
}

ServeHost::Opened ServeHost::openLive(const control::AudioRequest& request, bool fromCommandLine,
                                      std::vector<Diagnostic> notes) {
    const bool play = loop_ != nullptr;
    const double preferred = request.sampleRate > 0.0 ? request.sampleRate : (play ? loop_->file.sampleRate : 0.0);
    const std::uint32_t frames = request.bufferFrames > 0 ? request.bufferFrames : (play ? kPlayFrames : kLiveFrames);
    const audio::StreamRequest wanted{request.device, preferred, frames, play,
                                      fromCommandLine && args_.text("strict-sr", "no") != "no",
                                      play ? std::string() : request.inputDevice};
    // --map is for the device named on the command line, not for one picked later.
    const Args args = fromCommandLine ? args_ : args_.with("map", "");
    std::vector<Diagnostic> errors;
    if (system_ == nullptr) return {nullptr, {{Severity::Error, "/device", "no live audio backend on this platform yet"}}};
    // A named device opens with its own system; the automatic choice tries each in turn.
    std::vector<audio::AudioSystem*> candidates = liveSystems();
    if (!request.device.empty()) {
        audio::AudioSystem* owner = ownerOf(request.device);
        candidates = {owner != nullptr ? owner : system_};
        if (!wanted.inputDevice.empty() && wanted.inputDevice != request.device && ownerOf(wanted.inputDevice) != candidates[0]) {
            return {nullptr, {{Severity::Error, "/inputDevice", "input and output must use the same driver"}}};
        }
    }
    std::optional<Setup> setup;
    audio::AudioSystem* system = nullptr;
    for (audio::AudioSystem* candidate : candidates) {
        errors.clear();
        setup = negotiateSetup(*candidate, args, wanted, graphInputs(), graphOutputs(), errors);
        if (setup) {
            system = candidate;
            break;
        }
    }
    if (!setup) return {nullptr, std::move(errors)};
    setup->notes.insert(setup->notes.begin(), notes.begin(), notes.end());
    std::vector<std::vector<float>> loop;
    if (play) {
        loop = loop_->channelsAt(setup->config.sampleRate, graphInputs());
        setup->notes.push_back({Severity::Warning, "/inputs", "inputs play '" + loop_->path + "' in a loop (" +
                                                                  std::to_string(loop.size()) + " ch)"});
    } else {
        const auto checks = audio::checkGraphAgainstMap(plane_ ? plane_->graph() : initialGraph_, setup->map);
        printDiagnostics("graph", checks);
        setup->notes.insert(setup->notes.end(), checks.begin(), checks.end());
    }
    try {
        return {std::make_unique<LiveBackend>(*system, engine_, std::move(*setup), std::move(loop)), {}};
    } catch (const std::exception& e) {
        std::cerr << "serve: cannot open the device: " << e.what() << "\n";
        return {nullptr, {{Severity::Error, "/device", std::string("cannot open the device: ") + e.what()}}};
    }
}

std::string ServeHost::adopt(std::unique_ptr<Backend> backend, const control::AudioRequest& request,
                             bool fromCommandLine) {
    if (!backend) return "no stream";
    if (plane_ != nullptr) {
        const auto prepared = plane_->prepare(backend->spec());
        if (!prepared.ok) { // never run a graph compiled for another rate
            printDiagnostics("graph", prepared.errors);
            return prepared.errors.empty() ? "the graph does not compile for this stream" : prepared.errors.front().message;
        }
    }
    try {
        backend->start();
    } catch (const std::exception& e) {
        std::cerr << "serve: cannot start the stream: " << e.what() << "\n";
        return e.what();
    }
    backend_ = std::move(backend);
    current_ = request;
    current_.bufferFrames = backend_->spec().maxBlockFrames;
    currentFromCommandLine_ = fromCommandLine;
    std::cerr << "serve: audio now " << modeText(backend_->info()) << "\n";
    return {};
}

void ServeHost::runSimulation(const control::AudioRequest& like, std::vector<Diagnostic> notes) {
    const control::AudioRequest sim{kSimulationUid, like.sampleRate, like.bufferFrames, {}};
    Opened opened = openSimulation(sim, std::move(notes));
    if (adopt(std::move(opened.backend), sim, false).empty()) return;
    // Not even the simulation starts (no thread, or the graph does not compile):
    // keep an idle one so the host always has a stream to report on.
    backend_ = openSimulation(sim, {{Severity::Error, "/device", "audio stopped: the simulation cannot start"}}).backend;
    current_ = sim;
}

control::AudioSwitch ServeHost::select(const control::AudioRequest& request) {
    control::AudioRequest wanted = withRemembered(request);
    if (wanted.bufferFrames == 0) wanted.bufferFrames = current_.bufferFrames; // keep the current size
    control::AudioRequest previous = current_;
    previous.sampleRate = backend_->spec().sampleRate; // reopen exactly what ran, not the preference
    const bool previousFromCommandLine = currentFromCommandLine_;
    backend_->stop();
    backend_.reset(); // the device is released before anything reopens it
    std::vector<Diagnostic> errors;
    try {
        Opened opened = open(wanted, false, {});
        errors = std::move(opened.errors);
        if (opened.backend) {
            std::vector<Diagnostic> notes = opened.backend->notes();
            const std::string failed = adopt(std::move(opened.backend), wanted, false);
            if (failed.empty()) {
                remember(wanted);
                return {true, {}, {}, std::move(notes), true};
            }
            errors.push_back({Severity::Error, "/device", "cannot start the stream: " + failed});
        }
        // Back to what was running; if even that is gone, to the simulation.
        Opened back = open(previous, previousFromCommandLine, {});
        if (!back.backend || !adopt(std::move(back.backend), previous, previousFromCommandLine).empty()) {
            runSimulation(previous, {{Severity::Warning, "/device", "the previous device could not be reopened"}});
        }
    } catch (const std::exception& e) {
        errors.push_back({Severity::Error, "/device", std::string("audio switch failed: ") + e.what()});
        if (!backend_) runSimulation(previous, {{Severity::Warning, "/device", errors.back().message}});
    }
    const std::string message = errors.empty() ? "the device cannot be used" : errors.front().message;
    return {false, "device_unavailable", message, std::move(errors), true};
}

bool ServeHost::recover() {
    const char* reason = backend_->failure();
    if (reason == nullptr) return false;
    std::cerr << "serve: " << reason << "\n";
    const std::string uid = backend_->uid();
    const std::string inputUid = backend_->inputUid();
    backend_->stop();
    backend_.reset();
    std::vector<Diagnostic> notes{{Severity::Warning, "/device", reason}};
    try {
        audio::AudioSystem* owner = ownerOf(uid);
        if (reason == audio::kRateChanged && owner != nullptr) { // someone changed the rate elsewhere: follow the device
            control::AudioRequest follow{uid, 0.0, current_.bufferFrames, inputUid == uid ? std::string() : inputUid};
            for (const auto& d : owner->enumerateDevices()) {
                if (d.uid == uid) follow.sampleRate = d.currentSampleRate;
            }
            Opened again = open(follow, currentFromCommandLine_, notes);
            if (again.backend && adopt(std::move(again.backend), follow, currentFromCommandLine_).empty()) return true;
        }
    } catch (const std::exception& e) {
        notes.push_back({Severity::Warning, "/device", std::string("cannot reopen the device: ") + e.what()});
    }
    notes.push_back({Severity::Warning, "/device", "running simulated until a device is chosen"});
    runSimulation(current_, std::move(notes));
    return true;
}

std::vector<audio::AudioSystem*> ServeHost::liveSystems() const {
    if (system_ == nullptr) return {};
    if (args_.has("driver")) return {system_};
    std::vector<audio::AudioSystem*> all;
    for (const auto& s : systems_) all.push_back(s.get());
    return all;
}

audio::AudioSystem* ServeHost::ownerOf(const std::string& uid) {
    if (const auto it = owners_.find(uid); it != owners_.end()) return it->second;
    for (audio::AudioSystem* s : liveSystems()) {
        try {
            for (const auto& d : s->enumerateDevices()) owners_[d.uid] = s;
        } catch (const std::exception&) {
            // a system that cannot list its devices owns none
        }
    }
    const auto it = owners_.find(uid);
    return it != owners_.end() ? it->second : nullptr;
}

std::vector<audio::DeviceInfo> ServeHost::hardwareDevices() {
    std::vector<audio::DeviceInfo> devices;
    for (audio::AudioSystem* s : liveSystems()) {
        try {
            for (auto& d : s->enumerateDevices()) devices.push_back(std::move(d));
        } catch (const std::exception&) {
            // a system that cannot list its devices adds none
        }
    }
    return devices;
}

bool ServeHost::canPairDevices() const {
    const auto systems = liveSystems();
    return std::any_of(systems.begin(), systems.end(), [](const audio::AudioSystem* s) { return s->canPairDevices(); });
}

std::string ServeHost::devicesJson() {
    std::vector<audio::DeviceInfo> devices{simulationDevice(graphInputs(), graphOutputs(), backend_->info())};
    std::vector<audio::AudioSystem*> sources{nullptr}; // per device: its system (none for the simulation)
    for (audio::AudioSystem* s : liveSystems()) {
        try {
            for (auto& d : s->enumerateDevices()) {
                owners_[d.uid] = s;
                devices.push_back(std::move(d));
                sources.push_back(s);
            }
        } catch (const std::exception& e) {
            std::cerr << "serve: cannot list " << s->name() << " devices: " << e.what() << "\n";
        }
    }
    auto doc = nlohmann::json::parse(control::devicesToJson(devices, -1));
    auto& list = doc["devices"];
    for (std::size_t i = 0; i < list.size() && i < sources.size(); ++i) {
        list[i]["driverName"] = sources[i] != nullptr ? sources[i]->name() : std::string();
        list[i]["pairable"] = sources[i] != nullptr && sources[i]->canPairDevices();
    }
    doc["current"] = backend_->uid();
    doc["currentInput"] = backend_->inputUid();
    doc["inputsFromFile"] = loop_ ? nlohmann::json(loop_->path) : nlohmann::json(nullptr);
    return doc.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace hep::cli
