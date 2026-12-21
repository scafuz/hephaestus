#include "cli_common.hpp"

#include "hep/control/graph_json.hpp"
#include "hep/offline/renderer.hpp"
#include "hep/offline/wav_io.hpp"

#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace hep::cli {
namespace {

offline::SampleFormat parseFormat(const std::string& s) {
    if (s == "f32") return offline::SampleFormat::Float32;
    if (s == "s24") return offline::SampleFormat::Pcm24;
    if (s == "s16") return offline::SampleFormat::Pcm16;
    throw std::invalid_argument("--format must be f32, s24 or s16");
}

void requirePositional(const Args& args, std::size_t n, const char* what) {
    if (args.positional().size() != n) {
        throw std::invalid_argument(std::string("expected ") + what);
    }
}

} // namespace

int cmdNodes(const Args& args) {
    requirePositional(args, 0, "no positional arguments");
    std::cout << control::catalogToJson(NodeRegistry::withBuiltins()) << "\n";
    return kExitOk;
}

int cmdValidate(const Args& args) {
    requirePositional(args, 1, "<graph.json>");
    const PrepareSpec spec{args.number("sr", 48000.0), args.uint("block", 32, 1, 65536)};
    auto parsed = control::parseGraphJson(readTextFile(args.positional()[0]));
    if (!parsed.graph) {
        std::cout << R"({"ok":false,"errors":)" << control::diagnosticsToJson(parsed.errors, -1) << "}\n";
        return kExitInvalid;
    }
    const auto assets = openAssets(args, &*parsed.graph);
    const auto compiled = compileGraph(*parsed.graph, NodeRegistry::withBuiltins(), spec, assets.get());
    std::cout << R"({"ok":)" << (compiled.ok() ? "true" : "false");
    if (compiled.ok()) {
        std::cout << R"(,"nodes":)" << compiled.graph->nodeCount() << R"(,"latencySamples":)"
                  << compiled.graph->latencySamples();
    }
    std::cout << R"(,"errors":)" << control::diagnosticsToJson(compiled.errors, -1) << R"(,"warnings":)"
              << control::diagnosticsToJson(compiled.warnings, -1) << "}\n";
    return compiled.ok() ? kExitOk : kExitInvalid;
}

int cmdRender(const Args& args) {
    requirePositional(args, 3, "<graph.json> <in.wav> <out.wav>");
    const auto& pos = args.positional();
    const std::vector<std::uint32_t> pattern = args.uintList("block", "32");
    const auto format = parseFormat(args.text("format", "f32"));
    const offline::AudioFile input = offline::readWav(pos[1]);

    std::uint32_t maxBlock = 0;
    for (std::uint32_t b : pattern) maxBlock = std::max(maxBlock, b);
    LoadedGraph loaded = loadGraph(pos[0], PrepareSpec{static_cast<double>(input.sampleRate), maxBlock}, args);
    if (input.numChannels() != loaded.desc.numInputs) {
        std::cerr << "warning: file has " << input.numChannels() << " channels, graph expects "
                  << loaded.desc.numInputs << " (missing inputs are silent)\n";
    }

    Engine engine;
    engine.publish(std::move(loaded.graph));
    const offline::RenderOptions options{pattern, loaded.desc.numOutputs,
                                         args.uint("tail", 0, 0, 48000u * 60u)};
    const offline::AudioFile out = offline::render(engine, input, options);
    offline::writeWav(pos[2], out, format);

    const EngineStats st = engine.stats();
    std::cerr << "rendered " << out.numFrames() << " frames, " << out.numChannels() << " channels, "
              << st.blocksProcessed << " blocks";
    if (st.nonFiniteSamples != 0) {
        std::cerr << ", WARNING " << st.nonFiniteSamples << " non-finite samples silenced";
    }
    std::cerr << "\n";
    return st.nonFiniteSamples == 0 ? kExitOk : kExitInvalid;
}

int cmdTones(const Args& args) {
    requirePositional(args, 1, "<out.wav>");
    const std::uint32_t channels = args.uint("channels", 8, 1, kMaxGraphPorts);
    const std::uint32_t sr = args.uint("sr", 48000, 8000, 384000);
    const double seconds = args.number("seconds", 2.0);
    if (seconds <= 0.0 || seconds > 600.0) {
        throw std::invalid_argument("--seconds must be in (0, 600]");
    }
    constexpr double kMaxSamples = 1 << 28; // keep the fixture under ~1 GiB in memory
    if (seconds * sr * channels > kMaxSamples) {
        throw std::invalid_argument("fixture too large: reduce --seconds, --channels or --sr");
    }
    const auto frames = static_cast<std::uint32_t>(seconds * sr);

    // Channel c: sine at 250·(c+1) Hz, -20 dBFS, plus a 0.5 impulse at
    // 100 ms + c·50 ms. Identifies channel order, swaps and offsets by ear,
    // spectrum or cross-correlation.
    offline::AudioFile out;
    out.sampleRate = sr;
    out.channels.assign(channels, std::vector<float>(frames, 0.0f));
    for (std::uint32_t c = 0; c < channels; ++c) {
        const double freq = 250.0 * (c + 1);
        for (std::uint32_t i = 0; i < frames; ++i) {
            out.channels[c][i] = static_cast<float>(0.1 * std::sin(2.0 * std::numbers::pi * freq * i / sr));
        }
        const auto impulse = static_cast<std::uint32_t>((0.1 + 0.05 * c) * sr);
        if (impulse < frames) {
            out.channels[c][impulse] = 0.5f;
        }
    }
    offline::writeWav(args.positional()[0], out, parseFormat(args.text("format", "s24")));
    return kExitOk;
}

} // namespace hep::cli
