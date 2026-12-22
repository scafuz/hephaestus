// `dsp-cli serve`: runs the engine and exposes the UI protocol over a local
// WebSocket (docs/protocol/ui-engine-v1.md). Audio comes from the real device
// (live) or from a simulated stream (--sim), so the UI can be developed without
// an interface connected.

#include "cli_common.hpp"
#include "live_support.hpp"
#include "sim_driver.hpp"
#include "ws_server.hpp"

#include "hep/control/device_json.hpp"
#include "hep/control/graph_json.hpp"
#include "hep/control/protocol.hpp"
#include "hep/dsp/resample.hpp"
#include "hep/offline/wav_io.hpp"

#if defined(__APPLE__)
#include "hep/coreaudio/coreaudio.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <thread>

namespace hep::cli {
namespace {

constexpr int kDefaultPort = 8787;
constexpr auto kPollInterval = std::chrono::milliseconds(10);
constexpr auto kTelemetryInterval = std::chrono::milliseconds(66); // ~15 Hz (spec §7: 10–30 Hz)

// Where the audio comes from. Created before the graph is compiled (the device
// decides the real buffer size), started after it is published.
class Backend {
public:
    virtual ~Backend() = default;
    virtual PrepareSpec spec() const = 0;
    virtual control::ServerInfo info() const = 0;
    virtual std::string setupJson() const = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual control::HostStatus status() = 0;
    virtual const char* failure() { return nullptr; } // non-null: stop serving
};

class SimBackend final : public Backend {
public:
    SimBackend(Engine& engine, const GraphDesc& graph, double sampleRate, std::uint32_t frames)
        : sampleRate_(sampleRate), frames_(frames), inputs_(graph.numInputs), outputs_(graph.numOutputs),
          driver_(engine, graph.numInputs, graph.numOutputs, sampleRate, frames) {}
    PrepareSpec spec() const override { return {sampleRate_, frames_}; }
    control::ServerInfo info() const override { return {"sim", "Simulation", sampleRate_, frames_}; }
    // A virtual device with exactly the graph's ports, auto-mapped: same names as on real hardware.
    std::string setupJson() const override {
        audio::StreamConfig cfg;
        cfg.device.uid = "hep.sim";
        cfg.device.name = "Simulation";
        cfg.device.transport = "virtual";
        cfg.sampleRate = sampleRate_;
        cfg.bufferFrames = frames_;
        cfg.inputChannels = cfg.device.inputChannels = inputs_;
        cfg.outputChannels = cfg.device.outputChannels = outputs_;
        const auto map = audio::buildChannelMap(nullptr, inputs_, outputs_, inputs_, outputs_);
        return control::streamSetupToJson(cfg, *map.map, {}, -1);
    }
    void start() override { driver_.start(); }
    void stop() override { driver_.stop(); }
    control::HostStatus status() override { return driver_.status(); }

private:
    double sampleRate_;
    std::uint32_t frames_;
    std::uint32_t inputs_;
    std::uint32_t outputs_;
    SimDriver driver_;
};

#if defined(__APPLE__)
class LiveBackend final : public Backend {
public:
    // loop: optional input channels played instead of the device inputs ("play" mode).
    LiveBackend(Engine& engine, Setup setup, std::vector<std::vector<float>> loop = {})
        : setup_(std::move(setup)), host_(engine), stream_(setup_.config, host_), playing_(!loop.empty()) {
        if (playing_) {
            player_.load(std::move(loop), stream_.maxFrames());
            host_.setPlayer(&player_);
        }
    }
    PrepareSpec spec() const override { return {setup_.config.sampleRate, stream_.bufferFrames()}; }
    control::ServerInfo info() const override {
        return {playing_ ? "play" : "live", setup_.config.device.name, setup_.config.sampleRate, stream_.bufferFrames()};
    }
    std::string setupJson() const override {
        audio::StreamConfig actual = setup_.config;
        actual.bufferFrames = stream_.bufferFrames();
        return control::streamSetupToJson(actual, setup_.map, setup_.notes, -1);
    }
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
        if (!last_.deviceAlive) return "device disconnected";
        if (last_.sampleRateChanged) return "device sample rate changed";
        return nullptr;
    }

private:
    Setup setup_;
    LiveHost host_;
    coreaudio::HalStream stream_;
    audio::LoopPlayer player_;
    bool playing_ = false;
    coreaudio::StreamStatus last_{};
};

// Rate to run the output device at: the file's if supported, else the first of
// 48/44.1 kHz it supports, else its first rate. --sr wins.
double playRate(const Args& args, const offline::AudioFile& file) {
    if (args.has("sr")) return args.number("sr", file.sampleRate);
    std::optional<audio::DeviceInfo> target;
    const auto devices = coreaudio::enumerateDevices();
    for (const auto& d : devices) {
        const bool named = args.has("device") && (d.uid == args.text("device", "") ||
                                                  d.name.find(args.text("device", "")) != std::string::npos);
        if (d.outputChannels > 0 && (named || (!args.has("device") && d.isDefaultOutput))) {
            target = d;
            break;
        }
    }
    if (!target || target->supportsSampleRate(file.sampleRate)) return file.sampleRate;
    for (double r : {48000.0, 44100.0}) {
        if (target->supportsSampleRate(r)) return r;
    }
    return target->sampleRates.empty() ? file.sampleRate : target->sampleRates.front().minimum;
}

// The system output, where the user is listening, unless --device says otherwise.
std::string playDevice(const Args& args) {
    if (args.has("device")) return args.text("device", "");
    for (const auto& d : coreaudio::enumerateDevices()) {
        if (d.isDefaultOutput && d.outputChannels > 0) return d.uid;
    }
    return {};
}

// --play file.wav: the file loops into the graph inputs, output to any device.
std::unique_ptr<Backend> makePlayBackend(const Args& args, Engine& engine, const GraphDesc& graph) {
    const std::string path = args.text("play", "");
    offline::AudioFile file = offline::readWav(path);
    if (file.numFrames() == 0) throw std::runtime_error(path + ": no audio");
    const double rate = playRate(args, file);
    Args deviceArgs = args.with("device", playDevice(args));
    auto setup = resolveSetup(deviceArgs, graph.numInputs, graph.numOutputs, true, rate);
    if (!setup) return nullptr;
    file.channels.resize(std::min(file.numChannels(), graph.numInputs));
    if (std::fabs(setup->config.sampleRate - file.sampleRate) >= 0.5) {
        std::cerr << "serve: converting " << path << " from " << file.sampleRate << " to "
                  << setup->config.sampleRate << " Hz\n";
        for (auto& ch : file.channels) ch = dsp::resampleOffline(ch, file.sampleRate, setup->config.sampleRate);
    }
    setup->notes.push_back({Diagnostic::Severity::Warning, "/inputs",
                            "inputs play '" + path + "' in a loop (" + std::to_string(file.numChannels()) + " ch)"});
    std::cerr << "serve: playing " << path << " in a loop into " << file.numChannels() << " input(s)\n";
    return std::make_unique<LiveBackend>(engine, std::move(*setup), std::move(file.channels));
}
#endif

std::unique_ptr<Backend> makeBackend(const Args& args, Engine& engine, const GraphDesc& graph) {
    const bool sim = args.text("sim", "no") != "no";
#if defined(__APPLE__)
    if (!sim && args.has("play")) return makePlayBackend(args, engine, graph);
    if (!sim) {
        auto setup = resolveSetup(args, graph.numInputs, graph.numOutputs);
        if (!setup) return nullptr;
        printDiagnostics("graph", audio::checkGraphAgainstMap(graph, setup->map));
        return std::make_unique<LiveBackend>(engine, std::move(*setup));
    }
#else
    if (!sim) std::cerr << "serve: no live audio backend on this platform yet, using --sim\n";
#endif
    return std::make_unique<SimBackend>(engine, graph, args.number("sr", 48000.0), args.uint("block", 32, 1, 8192));
}

// Control-thread loop: network events, telemetry, garbage collection.
class Session {
public:
    Session(WsServer& server, control::ProtocolHandler& handler, Engine& engine, control::TelemetryAggregator& telemetry,
            Backend& backend)
        : server_(server), handler_(handler), engine_(engine), telemetry_(telemetry), backend_(backend) {}

    int run() {
        const auto started = std::chrono::steady_clock::now();
        auto nextTelemetry = started;
        while (!stopRequested()) {
            std::this_thread::sleep_for(kPollInterval);
            for (auto& event : server_.drain()) onEvent(event);
            engine_.collectGarbage();
            const auto now = std::chrono::steady_clock::now();
            if (now < nextTelemetry) continue;
            nextTelemetry = now + kTelemetryInterval;
            const auto status = backend_.status();
            const double ms = std::chrono::duration<double, std::milli>(now - started).count();
            const std::string msg = telemetry_.update(engine_.readTelemetry(), status, ms);
            broadcast(msg, false); // non-essential: skipped for clients that fall behind
            if (const char* reason = backend_.failure()) {
                std::cerr << "serve: stopping, " << reason << "\n";
                return kExitInvalid;
            }
        }
        return kExitOk;
    }

private:
    void onEvent(const WsServer::Event& e) {
        prune();
        switch (e.kind) {
        case WsServer::Event::Kind::Open:
            clients_.push_back(e.client);
            for (const auto& m : handler_.welcome()) WsServer::send(e.client, m);
            break;
        case WsServer::Event::Kind::Message: {
            if (!isClient(e.client)) return; // origin was rejected
            const auto out = handler_.handle(e.text); // never throws
            for (const auto& m : out.reply) WsServer::send(e.client, m);
            for (const auto& m : out.broadcast) broadcast(m);
            break;
        }
        case WsServer::Event::Kind::Close: break; // pruned once expired
        }
    }
    bool isClient(const WsServer::Client& c) const {
        return std::any_of(clients_.begin(), clients_.end(),
                           [&](const WsServer::Client& k) { return !k.owner_before(c) && !c.owner_before(k); });
    }
    void prune() {
        clients_.erase(std::remove_if(clients_.begin(), clients_.end(), [](const auto& c) { return c.expired(); }),
                       clients_.end());
    }
    void broadcast(const std::string& msg, bool essential = true) {
        for (const auto& c : clients_) WsServer::send(c, msg, essential);
    }

    WsServer& server_;
    control::ProtocolHandler& handler_;
    Engine& engine_;
    control::TelemetryAggregator& telemetry_;
    Backend& backend_;
    std::vector<WsServer::Client> clients_;
};

std::string listenHost(const Args& args) {
    const std::string host = args.text("host", "127.0.0.1");
    if (host != "127.0.0.1" && host != "localhost" && host != "::1") {
        std::cerr << "serve: warning, listening on " << host
                  << ": the protocol has no authentication, any device on that network can control the engine\n";
    }
    return host;
}

} // namespace

int cmdServe(const Args& args) {
    if (args.positional().size() != 1) throw std::invalid_argument("expected <graph.json>");
    auto parsed = control::parseGraphJson(readTextFile(args.positional()[0]));
    if (!parsed.graph) {
        printDiagnostics("graph", parsed.errors);
        return kExitInvalid;
    }
    installSignalHandlers();
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    auto backend = makeBackend(args, *engine, *parsed.graph);
    if (!backend) return kExitInvalid;

    const auto assets = openAssets(args, &*parsed.graph, true); // the UI may import files
    std::cerr << "serve: assets in " << assets->directory().string() << "\n";
    control::ControlPlane plane(*engine, registry, backend->spec(), assets.get());
    const auto loaded = plane.load(*parsed.graph);
    printDiagnostics("graph", loaded.warnings);
    if (!loaded.ok) {
        printDiagnostics("graph", loaded.errors);
        return kExitInvalid;
    }
    control::TelemetryAggregator telemetry;
    control::BlockPresetStore presets(args.text("presets", control::BlockPresetStore::defaultDirectory().string()));
    std::cerr << "serve: block presets in " << args.text("presets", control::BlockPresetStore::defaultDirectory().string()) << "\n";
    control::ProtocolHandler handler(plane, registry, telemetry, backend->info(), backend->setupJson(), &presets);

    const std::string host = listenHost(args);
    const std::string token = args.text("token", control::generateSessionToken());
    WsServer server(host, static_cast<int>(args.uint("port", kDefaultPort, 0, 65535)), token);
    if (const std::string error = server.start(); !error.empty()) {
        std::cerr << "serve: cannot listen: " << error << "\n";
        return kExitUsage;
    }
    backend->start();
    const auto info = backend->info();
    const std::string address = host + ":" + std::to_string(server.port());
    std::cerr << "serve: " << info.mode << " " << (info.device.empty() ? "" : info.device + " ") << info.sampleRate
              << " Hz / " << info.bufferFrames << " frames on ws://" << address << " (Ctrl-C to stop)\n"
              << "serve: editor   ui/editor/index.html?ws=" << address << "&token=" << token << "\n"
              << "serve: console  ui/dev/index.html?ws=" << address << "&token=" << token << "\n";

    Session session(server, handler, *engine, telemetry, *backend);
    const int code = session.run();
    server.stop();
    backend->stop();
    return code;
}

} // namespace hep::cli
