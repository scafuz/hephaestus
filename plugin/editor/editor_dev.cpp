// Development tool: the plugin's engine and editor server without a DAW, so the
// editor page can be opened in a browser as the plugin window shows it.
//   plugin-editor-dev <graph.json> [port]
// Prints the editor address; Ctrl-C stops. Not shipped.

#include "editor_server.hpp"

#include "hep/control/asset_store.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/midi_service.hpp"

#include <array>
#include <string>
#include <atomic>
#include <chrono>
#include <csignal>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_stop{false};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: plugin-editor-dev <graph.json> [--live]\n";
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary | std::ios::ate);
    hep::plugin::LocalEngineOptions options;
    options.initialGraphJson.resize(static_cast<std::size_t>(std::max<std::streamoff>(0, in.tellg())));
    in.seekg(0);
    in.read(options.initialGraphJson.data(), static_cast<std::streamsize>(options.initialGraphJson.size()));
    options.assetsDir = hep::control::AssetStore::defaultDirectory();
    options.presetsDir = hep::control::BlockPresetStore::defaultDirectory();
    // --live: the LIVE plugin's show library and MIDI file (plugin_edition.hpp).
    const bool live = argc > 2 && std::string(argv[2]) == "--live";
    options.rigsDir = hep::control::BlockPresetStore::defaultDirectory().parent_path() / (live ? "shows" : "rigs");
    options.midiFile = hep::control::MidiService::defaultFile().parent_path() / (live ? "plugin-live-midi.json" : "plugin-midi.json");
    options.inputs = hep::plugin::kMaxPluginChannels; // every bus, as the plugin
    options.outputs = hep::plugin::kMaxPluginChannels;
    options.hostName = "Development host";
    hep::plugin::LocalEngine engine(options);
    if (!engine.activate(48000.0, 128).ok) return 1;
    hep::plugin::EditorServer server(engine);
    if (const auto error = server.start(); !error.empty()) {
        std::cerr << "cannot listen: " << error << "\n";
        return 1;
    }
    std::cout << (live ? "ui/live/index.html" : "ui/editor/index.html") << "?ws=127.0.0.1:" << server.port() << "&token=" << server.token() << std::endl;
    std::signal(SIGINT, [](int) { g_stop = true; });
    std::signal(SIGTERM, [](int) { g_stop = true; });
    // A silent "DAW" with every bus: keeps the engine running so meters and telemetry move.
    constexpr std::uint32_t kCh = hep::plugin::kMaxPluginChannels;
    std::vector<std::vector<float>> inBuf(kCh, std::vector<float>(128)), outBuf(kCh, std::vector<float>(128));
    std::array<const float*, kCh> ins{};
    std::array<float*, kCh> outs{};
    for (std::uint32_t c = 0; c < kCh; ++c) {
        ins[c] = inBuf[c].data();
        outs[c] = outBuf[c].data();
    }
    while (!g_stop) {
        engine.process(ins.data(), kCh, outs.data(), kCh, 128, false);
        std::this_thread::sleep_for(std::chrono::microseconds(2667));
    }
    return 0;
}
