// dsp-cli — command line front-end of the Hephaestus engine (spec §12, F0).

#include "cli_common.hpp"

#include "hep/control/graph_json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace hep::cli {

Args::Args(int argc, char** argv, int first) {
    for (int i = first; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("--", 0) == 0) {
            if (i + 1 >= argc) {
                throw std::invalid_argument("option " + a + " needs a value");
            }
            options_[a.substr(2)] = argv[++i];
        } else {
            positional_.push_back(a);
        }
    }
}

std::string Args::text(const std::string& key, const std::string& fallback) const {
    const auto it = options_.find(key);
    return it == options_.end() ? fallback : it->second;
}

std::uint32_t Args::uint(const std::string& key, std::uint32_t fallback, std::uint32_t minValue,
                         std::uint32_t maxValue) const {
    const auto it = options_.find(key);
    if (it == options_.end()) {
        return fallback;
    }
    std::uint32_t v = 0;
    const char* b = it->second.data();
    const char* e = b + it->second.size();
    const auto [end, ec] = std::from_chars(b, e, v);
    if (ec != std::errc{} || end != e || v < minValue || v > maxValue) {
        throw std::invalid_argument("--" + key + " must be an integer in [" + std::to_string(minValue) + ", " +
                                    std::to_string(maxValue) + "]");
    }
    return v;
}

double Args::number(const std::string& key, double fallback) const {
    const auto it = options_.find(key);
    if (it == options_.end()) {
        return fallback;
    }
    std::size_t used = 0;
    double v = 0.0;
    try {
        v = std::stod(it->second, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used != it->second.size() || !std::isfinite(v)) {
        throw std::invalid_argument("--" + key + " must be a number");
    }
    return v;
}

std::vector<std::uint32_t> Args::uintList(const std::string& key, const std::string& fallback) const {
    std::vector<std::uint32_t> out;
    std::stringstream ss(text(key, fallback));
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::uint32_t v = 0;
        const auto [end, ec] = std::from_chars(item.data(), item.data() + item.size(), v);
        if (ec != std::errc{} || end != item.data() + item.size() || v == 0 || v > 65536) {
            throw std::invalid_argument("--" + key + " must be a comma separated list of integers in [1, 65536]");
        }
        out.push_back(v);
    }
    if (out.empty()) {
        throw std::invalid_argument("--" + key + " is empty");
    }
    return out;
}

std::string readTextFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error("cannot read '" + path + "'");
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::unique_ptr<control::AssetStore> openAssets(const Args& args, const GraphDesc* graph, bool always) {
    const bool cites = graph && std::any_of(graph->nodes.begin(), graph->nodes.end(), [](const NodeSpec& n) { return !n.assets.empty(); });
    if (!always && !cites && !args.has("assets")) return nullptr;
    const std::string dir = args.text("assets", control::AssetStore::defaultDirectory().string());
    return std::make_unique<control::AssetStore>(dir);
}

LoadedGraph loadGraph(const std::string& path, const PrepareSpec& spec, const Args& args) {
    auto parsed = control::parseGraphJson(readTextFile(path));
    if (!parsed.graph) {
        std::cerr << control::diagnosticsToJson(parsed.errors) << "\n";
        throw std::runtime_error("invalid graph document '" + path + "'");
    }
    const auto assets = openAssets(args, &*parsed.graph);
    auto compiled = compileGraph(*parsed.graph, NodeRegistry::withBuiltins(), spec, assets.get());
    if (!compiled.warnings.empty()) {
        std::cerr << control::diagnosticsToJson(compiled.warnings) << "\n";
    }
    if (!compiled.ok()) {
        std::cerr << control::diagnosticsToJson(compiled.errors) << "\n";
        throw std::runtime_error("graph '" + path + "' does not compile");
    }
    return {std::move(*parsed.graph), std::move(compiled.graph)};
}

} // namespace hep::cli

namespace {

void usage() {
    std::cerr << R"(usage: dsp-cli <command> [options]

commands:
  nodes                               print the node catalog (JSON)
  validate <graph.json>               parse and compile a graph, print diagnostics (JSON)
           [--sr 48000] [--block 32]
  render <graph.json> <in.wav> <out.wav>
           [--block 32 | --block 7,64,13] [--format f32|s24|s16] [--tail 0]
  bench <graph.json> [--sr 48000] [--block 32] [--seconds 10] [--json out.json]
  tones <out.wav> [--channels 8] [--seconds 2] [--sr 48000] [--format s24]
                                      fixture: distinct tone + staggered impulse per channel
  devices                             real devices: channels, rates, buffers, mapping in use
                                      --driver <id> (devices, run, serve, profile): the audio
                                      system, e.g. coreaudio; default: the platform's first
  run <graph.json> [--device <uid|name>] [--sr <Hz>] [--strict-sr yes] [--block 32] [--seconds 0] [--map ...]
                                      live: negotiate device, map ports to real channels, stream
                                      (outputs start muted and fade in; Ctrl-C to stop)
                                      --sr is a preference: a device without it runs at its own
                                      rate (no resampling); --strict-sr yes makes that an error
                                      --input-device <uid|name>: inputs from another device than
                                      --device (outputs); the two are paired, drift-compensated
  serve <graph.json> [--sim yes] [--port 8787] [--host 127.0.0.1] [--token <fixed>] [--play file.wav] [--device ...] [--input-device ...] [--sr] [--block] [--map ...]
                                      UI protocol over WebSocket (docs/protocol/ui-engine-v1.md);
                                      --sim yes: simulated audio, no interface needed
                                      (without a usable device serve starts simulated too);
                                      the UI changes device, rate and buffer while running
                                      --play file.wav: the file loops into the inputs, output to
                                      any device (speakers, headphones): no interface needed
  asset import <file.wav|file.nam>... [--category <path>] [--collection <name>] | asset list | asset factory
                                      the IR / NAM store graphs cite by hash ("assets");
                                      factory: adds our own cabinet IRs (rendered from hep.cabsim)
  profile [save] [--device <uid|name>] [--map ...] [--id <name>]
                                      show the port mapping for a device; 'save' stores it as
                                      your personal profile for that exact device

port mapping (any interface works without configuration):
  logical ports follow the reference layout and fill the device channels in order
  (in1 Guitar Hi-Z 1, in2 Hi-Z 2, in3-4 FX Return 1, ... out1-2 Main, out3-4 FX Send 1, ...).
  --map in1=3,in3=none,out3=4   move or disconnect ports (1-based, as on the interface)
  --profiles dir1:dir2          profile search path (default: user profiles, configs/devices)

assets: --assets DIR selects the store (default: the user's Hephaestus assets folder);
  serve always opens it, the other commands only when the graph cites a file
presets: --presets DIR (serve) selects the user's block presets folder (default: next to the assets)
exit codes: 0 ok, 1 invalid graph / failed check, 2 usage or I/O error
)";
}

} // namespace

int main(int argc, char** argv) {
    using namespace hep::cli;
    if (argc < 2) {
        usage();
        return kExitUsage;
    }
    const std::string command = argv[1];
    try {
        const Args args(argc, argv, 2);
        if (command == "nodes") return cmdNodes(args);
        if (command == "validate") return cmdValidate(args);
        if (command == "asset") return cmdAsset(args);
        if (command == "render") return cmdRender(args);
        if (command == "bench") return cmdBench(args);
        if (command == "tones") return cmdTones(args);
        if (command == "devices") return cmdDevices(args);
        if (command == "run") return cmdRun(args);
        if (command == "profile") return cmdProfile(args);
        if (command == "serve") return cmdServe(args);
        if (command == "help" || command == "--help" || command == "-h") {
            usage();
            return kExitOk;
        }
        std::cerr << "unknown command '" << command << "'\n";
        usage();
        return kExitUsage;
    } catch (const std::invalid_argument& e) {
        std::cerr << "error: " << e.what() << "\n";
        return kExitUsage;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return kExitInvalid;
    }
}
