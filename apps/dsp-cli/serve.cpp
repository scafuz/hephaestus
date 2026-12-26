// `dsp-cli serve`: runs the engine and exposes the UI protocol over a local
// WebSocket (docs/protocol/ui-engine-v1.md). Audio comes from the real device
// (live), from a device with a file looping into the inputs (--play) or from a
// simulated stream (--sim); the UI switches between them while serving.

#include "cli_common.hpp"
#include "live_support.hpp"
#include "serve_host.hpp"
#include "ws_server.hpp"

#include "hep/control/graph_json.hpp"
#include "hep/control/midi_service.hpp"
#include "hep/control/protocol.hpp"
#include "hep/control/rig_store.hpp"
#include "hep/midi/parser.hpp"
#include "hep/midi_io/midi_inputs.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <map>
#include <memory>
#include <thread>

namespace hep::cli {
namespace {

constexpr int kDefaultPort = 8787;
constexpr auto kPollInterval = std::chrono::milliseconds(10);
constexpr auto kTelemetryInterval = std::chrono::milliseconds(66); // ~15 Hz (spec §7: 10–30 Hz)
constexpr auto kMidiPortsInterval = std::chrono::seconds(1);      // MIDI devices plugged or unplugged

// Control-thread loop: network events, telemetry, garbage collection.
class Session {
public:
    Session(WsServer& server, control::ProtocolHandler& handler, Engine& engine, control::TelemetryAggregator& telemetry,
            ServeHost& host, midi_io::MidiInputs& midiIn, control::MidiService& midi)
        : server_(server), handler_(handler), engine_(engine), telemetry_(telemetry), host_(host), midiIn_(midiIn),
          midi_(midi) {}

    int run() {
        const auto started = std::chrono::steady_clock::now();
        auto nextTelemetry = started;
        auto nextPorts = started;
        while (!stopRequested()) {
            midiIn_.queue().waitFor(kPollInterval); // wakes at once for MIDI: no added latency
            onMidi(started);
            for (auto& event : server_.drain()) onEvent(event);
            engine_.collectGarbage();
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextPorts) {
                nextPorts = now + kMidiPortsInterval;
                if (midi_.setConnectedPorts(midiIn_.refresh())) broadcast(handler_.midiMessage());
            }
            if (now < nextTelemetry) continue;
            nextTelemetry = now + kTelemetryInterval;
            const auto status = host_.status();
            const double ms = std::chrono::duration<double, std::milli>(now - started).count();
            const std::string msg = telemetry_.update(engine_.readTelemetry(), status, ms);
            broadcast(msg, false); // non-essential: skipped for clients that fall behind
            if (host_.recover()) { // device unplugged or re-clocked: a new stream is running
                for (const auto& m : handler_.audioChanged()) broadcast(m);
            }
        }
        return kExitOk;
    }

private:
    // Each port has its own parser: running status belongs to one cable.
    void onMidi(std::chrono::steady_clock::time_point started) {
        auto events = midiIn_.queue().drain();
        if (events.empty()) return;
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        for (const auto& e : events) {
            parsers_[e.port].feed(e.bytes.data(), e.bytes.size(), [&](const midi::Message& m) {
                for (const auto& msg : handler_.midiInput(e.port, m, now).broadcast) broadcast(msg, isEssential(msg));
            });
        }
    }
    // Activity is only a light in the editor: skipped for clients that fall behind.
    static bool isEssential(const std::string& msg) { return msg.find(R"("type":"midi.activity")") == std::string::npos; }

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
    ServeHost& host_;
    midi_io::MidiInputs& midiIn_;
    control::MidiService& midi_;
    std::map<std::string, midi::Parser> parsers_;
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

int cmdServe(const Args& args) { return runServe(args, {}); }

int runServe(const Args& args, const ServeHooks& hooks) {
    if (args.positional().size() != 1) throw std::invalid_argument("expected <graph.json>");
    auto parsed = control::parseGraphJson(readTextFile(args.positional()[0]));
    if (!parsed.graph) {
        printDiagnostics("graph", parsed.errors);
        return kExitInvalid;
    }
    installSignalHandlers();
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    ServeHost audio(args, *engine, *parsed.graph);

    const auto assets = openAssets(args, &*parsed.graph, true); // the UI may import files
    std::cerr << "serve: assets in " << assets->directory().string() << "\n";
    control::ControlPlane plane(*engine, registry, audio.spec(), assets.get());
    audio.attach(plane);
    const auto loaded = plane.load(*parsed.graph);
    printDiagnostics("graph", loaded.warnings);
    if (!loaded.ok) {
        printDiagnostics("graph", loaded.errors);
        return kExitInvalid;
    }
    control::TelemetryAggregator telemetry;
    control::BlockPresetStore presets(args.text("presets", control::BlockPresetStore::defaultDirectory().string()));
    std::cerr << "serve: block presets in " << args.text("presets", control::BlockPresetStore::defaultDirectory().string()) << "\n";
    control::ProtocolHandler handler(plane, registry, telemetry, audio, &presets);
    const auto rigsDir = args.text("rigs", control::RigStore::defaultDirectory().string());
    control::RigStore rigs(rigsDir);
    control::MidiService midi(plane, args.text("midi-settings", control::MidiService::defaultFile().string()));
    handler.attachMidi(&midi, &rigs);
    const auto midiIn = midi_io::createMidiInputs();
    midi.setConnectedPorts(midiIn->refresh());
    std::cerr << "serve: rigs in " << rigsDir << ", MIDI via " << midiIn->systemName() << "\n";

    const std::string host = listenHost(args);
    const std::string token = args.text("token", control::generateSessionToken());
    WsServer server(host, static_cast<int>(args.uint("port", kDefaultPort, 0, 65535)), token);
    if (const std::string error = server.start(); !error.empty()) {
        std::cerr << "serve: cannot listen: " << error << "\n";
        return kExitUsage;
    }
    if (hooks.ready) hooks.ready(server.port());
    audio.start();
    const auto info = audio.info();
    const std::string address = host + ":" + std::to_string(server.port());
    std::cerr << "serve: " << info.mode << " " << (info.device.empty() ? "" : info.device + " ") << info.sampleRate
              << " Hz / " << info.bufferFrames << " frames on ws://" << address << " (Ctrl-C to stop)\n"
              << "serve: editor   ui/editor/index.html?ws=" << address << "&token=" << token << "\n"
              << "serve: console  ui/dev/index.html?ws=" << address << "&token=" << token << "\n";

    Session session(server, handler, *engine, telemetry, audio, *midiIn, midi);
    const int code = session.run();
    server.stop();
    audio.stop();
    return code;
}

} // namespace hep::cli
