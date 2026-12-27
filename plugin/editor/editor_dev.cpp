// Development tool: the plugin's engine and editor server without a DAW, so the
// editor page can be opened in a browser as the plugin window shows it.
//   plugin-editor-dev <graph.json> [port]
// Prints the editor address; Ctrl-C stops. Not shipped.

#include "editor_server.hpp"

#include "hep/control/asset_store.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/midi_service.hpp"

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
        std::cerr << "usage: plugin-editor-dev <graph.json>\n";
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary | std::ios::ate);
    hep::plugin::LocalEngineOptions options;
    options.initialGraphJson.resize(static_cast<std::size_t>(std::max<std::streamoff>(0, in.tellg())));
    in.seekg(0);
    in.read(options.initialGraphJson.data(), static_cast<std::streamsize>(options.initialGraphJson.size()));
    options.assetsDir = hep::control::AssetStore::defaultDirectory();
    options.presetsDir = hep::control::BlockPresetStore::defaultDirectory();
    options.rigsDir = hep::control::BlockPresetStore::defaultDirectory().parent_path() / "rigs";
    options.midiFile = hep::control::MidiService::defaultFile().parent_path() / "plugin-midi.json";
    options.hostName = "Development host";
    hep::plugin::LocalEngine engine(options);
    if (!engine.activate(48000.0, 128).ok) return 1;
    hep::plugin::EditorServer server(engine);
    if (const auto error = server.start(); !error.empty()) {
        std::cerr << "cannot listen: " << error << "\n";
        return 1;
    }
    std::cout << "ui/editor/index.html?ws=127.0.0.1:" << server.port() << "&token=" << server.token() << std::endl;
    std::signal(SIGINT, [](int) { g_stop = true; });
    std::signal(SIGTERM, [](int) { g_stop = true; });
    // A silent "DAW": keeps the engine running so meters and telemetry move.
    std::vector<float> l(128), r(128), ol(128), orr(128);
    const float* ins[2] = {l.data(), r.data()};
    float* outs[2] = {ol.data(), orr.data()};
    while (!g_stop) {
        engine.process(ins, 2, outs, 2, 128, false);
        std::this_thread::sleep_for(std::chrono::microseconds(2667));
    }
    return 0;
}
