// Live audio commands: `devices`, `profile`, `run`.
//
// Nothing about the interface is assumed: channel counts, rates and buffer
// range come from the driver; logical graph ports are laid onto the channels
// that really exist (auto mapping), optionally customised by a profile (per
// device, saved by the user) and by per-run --map overrides.

#include "cli_common.hpp"
#include "live_support.hpp"

#include "hep/audio/io_profile.hpp"
#include "hep/audio/port_router.hpp"
#include "hep/audio/safety_ramp.hpp"
#include "hep/control/device_json.hpp"
#include "hep/control/graph_json.hpp"
#include "hep/dsp/gain.hpp"

#include "hep/audio_systems/audio_systems.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace hep::cli {

namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(100);
constexpr int kPollsPerReport = 10; // status line every second
constexpr int kStalledReports = 2;  // no callbacks for 2 s → the device stopped



// --profiles dir1:dir2 replaces the default search path (user dir, configs/devices).
std::vector<std::string> profileDirectories(const Args& args) {
    const std::string list = args.text("profiles", "");
    if (list.empty()) return control::defaultProfileDirectories();
    std::vector<std::string> dirs;
    std::stringstream ss(list);
    for (std::string dir; std::getline(ss, dir, ':');) {
        if (!dir.empty()) dirs.push_back(dir);
    }
    return dirs;
}

std::vector<audio::IoProfile> loadProfilesFor(const Args& args) {
    std::vector<Diagnostic> errors;
    auto profiles = control::loadProfiles(profileDirectories(args), errors);
    printDiagnostics("profiles", errors);
    return profiles;
}

const audio::IoProfile* pickProfile(const std::vector<audio::IoProfile>& profiles, const audio::DeviceInfo& device) {
    const auto matches = audio::matchingProfiles(profiles, device);
    if (matches.size() > 1) {
        std::string ids;
        for (const auto* p : matches) ids += (ids.empty() ? "" : ", ") + p->id;
        std::cerr << "profiles: several match '" << device.name << "' (" << ids << "), using '" << matches.front()->id
                  << "'\n";
    }
    return matches.empty() ? nullptr : matches.front();
}

// Errors go to `errors`, mapping warnings to `notes`; both are printed too.
std::optional<audio::ChannelMap> resolveMap(const Args& args, const audio::StreamConfig& cfg, std::uint32_t graphInputs,
                                            std::uint32_t graphOutputs, bool outputOnly, std::vector<Diagnostic>& errors,
                                            std::vector<Diagnostic>& notes) {
    const auto profiles = loadProfilesFor(args);
    auto built = audio::buildChannelMap(pickProfile(profiles, cfg.device), graphInputs, graphOutputs,
                                        cfg.inputChannels, cfg.outputChannels);
    if (const std::string spec = args.text("map", ""); built.map && !spec.empty()) {
        std::vector<Diagnostic> parseErrors;
        const auto overrides = audio::parsePortOverrides(spec, parseErrors);
        if (!parseErrors.empty()) {
            printDiagnostics("map", parseErrors);
            errors.insert(errors.end(), parseErrors.begin(), parseErrors.end());
            return std::nullopt;
        }
        built = audio::applyOverrides(*built.map, overrides, cfg.inputChannels, cfg.outputChannels);
    }
    if (!built.map) {
        printDiagnostics("mapping", built.errors);
        errors.insert(errors.end(), built.errors.begin(), built.errors.end());
        return std::nullopt;
    }
    // With inputs from a file, unconnected device inputs are expected: not worth a warning.
    std::vector<Diagnostic> warnings;
    for (auto& w : built.warnings) {
        if (!(outputOnly && w.path == "/inputs")) warnings.push_back(std::move(w));
    }
    printDiagnostics("mapping", warnings);
    notes.insert(notes.end(), warnings.begin(), warnings.end());
    return std::move(built.map);
}

} // namespace


namespace {

std::optional<std::vector<audio::DeviceInfo>> listDevices(audio::AudioSystem& system, std::vector<Diagnostic>& errors) {
    try {
        return system.enumerateDevices();
    } catch (const std::exception& e) {
        errors.push_back({Diagnostic::Severity::Error, "/device", std::string("cannot list devices: ") + e.what()});
        printDiagnostics("device", errors);
        return std::nullopt;
    }
}

// Exact uid, else the one device with that direction whose name contains `wanted`.
const audio::DeviceInfo* pick(const std::vector<audio::DeviceInfo>& devices, const std::string& wanted, bool input,
                              std::vector<Diagnostic>& errors) {
    const auto has = [input](const audio::DeviceInfo& d) { return (input ? d.inputChannels : d.outputChannels) > 0; };
    const char* role = input ? "input" : "output";
    const audio::DeviceInfo* found = nullptr;
    int matches = 0;
    for (const auto& d : devices) {
        if (d.uid == wanted) {
            if (has(d)) return &d;
            errors.push_back({Diagnostic::Severity::Error, "/device", "'" + d.name + "' has no " + role + "s"});
            return nullptr;
        }
        if (has(d) && d.name.find(wanted) != std::string::npos) {
            found = &d;
            ++matches;
        }
    }
    if (matches == 1) return found;
    errors.push_back({Diagnostic::Severity::Error, "/device",
                      (matches == 0 ? "no " : "more than one ") + std::string(role) + " device matches '" + wanted + "'"});
    return nullptr;
}

// Inputs from one device, outputs to another: negotiated on the pair's shared
// rates and buffers, mapped on each half, then opened as a private aggregate.
std::optional<Setup> negotiatePair(audio::AudioSystem& system, const Args& args, const audio::StreamRequest& request,
                                   std::uint32_t graphInputs, std::uint32_t graphOutputs,
                                   std::vector<Diagnostic>& errors) {
    if (!system.canPairDevices()) {
        errors.push_back({Diagnostic::Severity::Error, "/inputDevice",
                          system.name() + " cannot join an input device and an output device: choose one device"});
        printDiagnostics("device", errors);
        return std::nullopt;
    }
    const auto devices = listDevices(system, errors);
    if (!devices) return std::nullopt;
    const auto* in = pick(*devices, request.inputDevice, true, errors);
    const auto* out = pick(*devices, request.device, false, errors);
    if (in == nullptr || out == nullptr) {
        printDiagnostics("device", errors);
        return std::nullopt;
    }
    if (in->uid == out->uid) { // one device after all: no aggregate
        audio::StreamRequest single = request;
        single.device = out->uid;
        single.inputDevice.clear();
        return negotiateSetup(system, args, single, graphInputs, graphOutputs, errors);
    }
    const audio::DeviceInfo pair = audio::pairDevices(*in, *out);
    auto selection = audio::selectDevice({pair}, {pair.uid, request.sampleRate, request.bufferFrames, false, request.strictRate});
    printDiagnostics("device", selection.notes);
    if (!selection.config) {
        if (audio::commonSampleRates(pair).empty()) {
            selection.errors = {{Diagnostic::Severity::Error, "/sampleRate",
                                 "'" + in->name + "' and '" + out->name + "' share no sample rate"}};
        }
        printDiagnostics("device", selection.errors);
        errors.insert(errors.end(), selection.errors.begin(), selection.errors.end());
        return std::nullopt;
    }
    std::vector<Diagnostic> notes = std::move(selection.notes);
    auto map = resolveMap(args, *selection.config, graphInputs, graphOutputs, false, errors, notes);
    if (!map) return std::nullopt;
    Setup setup{*selection.config, {}, std::move(notes), nullptr};
    try {
        setup.pair = system.pairDevices(in->uid, out->uid, setup.config.sampleRate);
    } catch (const std::exception& e) {
        errors.push_back({Diagnostic::Severity::Error, "/device", e.what()});
        printDiagnostics("device", errors);
        return std::nullopt;
    }
    setup.config.device = setup.pair->info();
    setup.config.inputChannels = setup.config.device.inputChannels;
    setup.config.outputChannels = setup.config.device.outputChannels;
    setup.map = audio::shiftMap(*map, 0, setup.pair->outputOffset());
    return setup;
}

} // namespace

std::optional<Setup> negotiateSetup(audio::AudioSystem& system, const Args& args, const audio::StreamRequest& request,
                                    std::uint32_t graphInputs, std::uint32_t graphOutputs,
                                    std::vector<Diagnostic>& errors) {
    if (!request.inputDevice.empty() && request.inputDevice != request.device) {
        return negotiatePair(system, args, request, graphInputs, graphOutputs, errors);
    }
    const auto devices = listDevices(system, errors);
    if (!devices) return std::nullopt;
    auto selection = audio::selectDevice(*devices, request);
    printDiagnostics("device", selection.notes);
    if (!selection.config) {
        printDiagnostics("device", selection.errors);
        errors.insert(errors.end(), selection.errors.begin(), selection.errors.end());
        return std::nullopt;
    }
    std::vector<Diagnostic> notes = std::move(selection.notes);
    auto map = resolveMap(args, *selection.config, graphInputs, graphOutputs, request.outputOnly, errors, notes);
    if (!map) return std::nullopt;
    return Setup{*selection.config, std::move(*map), std::move(notes), nullptr};
}

std::optional<Setup> resolveSetup(audio::AudioSystem& system, const Args& args, std::uint32_t graphInputs,
                                  std::uint32_t graphOutputs, bool outputOnly, double defaultRate) {
    const audio::StreamRequest request{args.text("device", ""), args.number("sr", defaultRate),
                                       args.uint("block", outputOnly ? 256 : 32, 1, 8192), outputOnly,
                                       args.text("strict-sr", "no") != "no", args.text("input-device", "")};
    std::vector<Diagnostic> errors;
    return negotiateSetup(system, args, request, graphInputs, graphOutputs, errors);
}

namespace {

std::string peakText(Engine& engine, const audio::ChannelMap& map) {
    const TelemetrySnapshot snap = engine.readTelemetry();
    std::string s;
    for (std::uint32_t p = 0; p < map.outputs.size() && p < snap.outputs.size(); ++p) {
        if (map.outputs[p] == audio::ChannelMap::kUnbound) continue;
        char buf[96];
        std::snprintf(buf, sizeof buf, " %s %.1f", map.outputNames[p].c_str(),
                      dsp::gainToDb(static_cast<double>(snap.outputs[p].peak)));
        s += buf;
    }
    return s;
}

const char* failureReason(const audio::StreamStatus& st, int stalledReports) {
    if (const char* reason = audio::streamFailure(st)) return reason;
    if (stalledReports >= kStalledReports) return "device stopped delivering audio";
    return nullptr;
}

// Streams until stop is requested, the time is up or the device fails.
int monitor(audio::AudioStream& stream, Engine& engine, const audio::ChannelMap& map, double seconds,
            double budgetUs) {
    const auto started = std::chrono::steady_clock::now();
    std::uint64_t lastCallbacks = 0;
    int stalled = 0;
    for (int poll = 1; !stopRequested(); ++poll) {
        std::this_thread::sleep_for(kPollInterval);
        engine.collectGarbage();
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (seconds > 0.0 && elapsed >= seconds) return kExitOk;
        if (poll % kPollsPerReport != 0) continue;

        const auto st = stream.status();
        std::fprintf(stderr, "callbacks %llu  overloads %llu  max %.0f/%.0f us  peaks dBFS:%s\n",
                     static_cast<unsigned long long>(st.callbacks), static_cast<unsigned long long>(st.overloads),
                     st.maxCallbackUs, budgetUs, peakText(engine, map).c_str());
        stalled = st.callbacks == lastCallbacks ? stalled + 1 : 0;
        lastCallbacks = st.callbacks;
        if (const char* reason = failureReason(st, stalled)) {
            std::cerr << "stopping: " << reason << "\n";
            return kExitInvalid;
        }
    }
    return kExitOk;
}

// The audio system --driver names (default: the platform's first). Throws when there is none.
struct System {
    audio_systems::Systems all = audio_systems::create();
    audio::AudioSystem& use(const Args& args) const {
        const std::string driver = args.text("driver", "");
        if (auto* s = audio_systems::find(all, driver)) return *s;
        if (all.empty()) throw std::runtime_error("no live audio backend on this platform yet");
        std::string names;
        for (const auto& s : all) names += (names.empty() ? "" : ", ") + s->driver();
        throw std::invalid_argument("unknown --driver '" + driver + "' (available: " + names + ")");
    }
};

} // namespace

int cmdDevices(const Args& args) {
    if (!args.positional().empty()) throw std::invalid_argument("devices takes no positional arguments");
    const System systems;
    const auto devices = systems.use(args).enumerateDevices();
    const auto profiles = loadProfilesFor(args);
    std::cout << control::devicesToJson(devices) << "\n";
    for (const auto& d : devices) {
        std::cerr << d.name << ": " << d.inputChannels << " in / " << d.outputChannels << " out, " << d.transport;
        if (!d.isFullDuplex()) {
            std::cerr << " (not full duplex: not usable)\n";
            continue;
        }
        const auto* p = audio::matchProfile(profiles, d);
        std::cerr << " -> " << (p != nullptr ? "profile " + p->id : std::string("auto mapping")) << "\n";
    }
    return kExitOk;
}

int cmdProfile(const Args& args) {
    const auto& pos = args.positional();
    const bool save = !pos.empty() && pos[0] == "save";
    if (pos.size() > 1 || (!pos.empty() && !save)) throw std::invalid_argument("usage: profile [save]");
    const std::uint32_t ports = args.uint("ports", audio::kReferencePorts, 1, kMaxGraphPorts);
    const System systems;
    const auto setup = resolveSetup(systems.use(args), args, ports, ports);
    if (!setup) return kExitInvalid;
    audio::IoProfile profile = audio::profileForDevice(setup->map, setup->config.device);
    if (const std::string id = args.text("id", ""); !id.empty()) profile.id = id;
    std::cout << control::profileToJson(profile) << "\n";
    if (save) {
        const std::string path = control::saveProfile(profile, control::userProfileDirectory());
        std::cerr << "saved " << path << " (used automatically whenever this device is connected)\n";
    }
    return kExitOk;
}

int cmdRun(const Args& args) {
    if (args.positional().size() != 1) throw std::invalid_argument("expected <graph.json>");
    const double seconds = args.number("seconds", 0.0); // 0 = until Ctrl-C
    auto parsed = control::parseGraphJson(readTextFile(args.positional()[0]));
    if (!parsed.graph) {
        printDiagnostics("graph", parsed.errors);
        return kExitInvalid;
    }
    const System systems;
    audio::AudioSystem& system = systems.use(args);
    const auto setup = resolveSetup(system, args, parsed.graph->numInputs, parsed.graph->numOutputs);
    if (!setup) return kExitInvalid;
    const audio::StreamConfig& cfg = setup->config;
    printDiagnostics("graph", audio::checkGraphAgainstMap(*parsed.graph, setup->map));

    installSignalHandlers();
    Engine engine;
    LiveHost host(engine);
    const auto opened = system.openStream(cfg, host);
    audio::AudioStream& stream = *opened;
    const auto assets = openAssets(args, &*parsed.graph);
    auto compiled = compileGraph(*parsed.graph, NodeRegistry::withBuiltins(),
                                 PrepareSpec{cfg.sampleRate, stream.bufferFrames()}, assets.get());
    printDiagnostics("graph", compiled.warnings);
    if (!compiled.ok()) {
        printDiagnostics("graph", compiled.errors);
        return kExitInvalid;
    }
    engine.publish(std::move(compiled.graph));
    host.prepare(setup->map, cfg.inputChannels, cfg.outputChannels, stream.maxFrames(), cfg.sampleRate);

    audio::StreamConfig actual = cfg;
    actual.bufferFrames = stream.bufferFrames();
    std::cout << control::streamSetupToJson(actual, setup->map, setup->notes) << std::endl;

    stream.start();
    const int exitCode = monitor(stream, engine, setup->map, seconds, stream.bufferFrames() / cfg.sampleRate * 1e6);
    stream.stop();
    return exitCode;
}

} // namespace hep::cli
