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
                                      --lan yes: listen on the network (0.0.0.0), serve the UI
                                      from --ui <dir> (default ui) on the same port, pair new
                                      clients with a code printed here (--clients <file>);
                                      pairing is open 10 minutes after start; --host-names a,b:
                                      names of the device besides its IP, localhost and *.local;
                                      --units <dir>: unit profiles (default configs/units)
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
rigs: --rigs DIR (serve) selects the rig library that MIDI program changes recall (default: next to the presets)
midi: serve listens to every MIDI input port; --midi-settings FILE selects the ports and mappings file
  (default: midi.json in the user's config folder; edited from the editor's MIDI panel, see docs/midi.md)
audio: serve remembers the last device, rate and buffer chosen in the UI and reopens them at start when no
  --device/--sim/--play is given; --audio-settings FILE selects that file (default: audio.json in the config folder)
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
