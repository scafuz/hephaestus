// dsp-cli asset import|list — the IR / NAM store (ADR-0003).
#include "cli_common.hpp"

#include "hep/engine/node_registry.hpp"
#include "hep/offline/wav_io.hpp"

#include <array>
#include <filesystem>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace hep::cli {

namespace {

std::vector<std::uint8_t> readBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read '" + path + "'");
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int importFiles(control::AssetStore& store, const std::vector<std::string>& files, const control::AssetStore::Placement& place) {
    int status = kExitOk;
    for (const std::string& file : files) {
        const auto r = store.import(file, readBytes(file), place);
        if (r.ok) {
            std::cout << control::assetInfoJson(r.info) << "\n";
        } else {
            std::cerr << file << ": " << r.code << ": " << r.message << "\n";
            status = kExitInvalid;
        }
    }
    return status;
}

// Our own cabinets, rendered from hep.cabsim (no third-party captures):
// low cut, high cut, resonance Hz / dB, mid dB, presence dB.
struct FactoryCab {
    const char* file;
    const char* category;
    std::array<double, 6> params;
};
constexpr std::array<FactoryCab, 5> kFactoryCabs = {{
    {"Hephaestus 1x12 open back.wav", "cabinets/guitar/1x12", {90, 6200, 125, 4, -2, 3}},
    {"Hephaestus 2x12 closed.wav", "cabinets/guitar/2x12", {80, 5600, 105, 5, -3, 2}},
    {"Hephaestus 4x12 closed.wav", "cabinets/guitar/4x12", {70, 5000, 95, 6, -4, 1.5}},
    {"Hephaestus bass 4x10.wav", "cabinets/bass/4x10", {45, 4800, 80, 5, -1, 1}},
    {"Hephaestus bass 1x15.wav", "cabinets/bass/1x15", {40, 3200, 70, 6, 0, -2}},
}};
constexpr double kFactoryRate = 48000.0;
constexpr std::uint32_t kFactoryFrames = 4096; // 85 ms: the filters have died out

std::vector<std::uint8_t> renderCab(const FactoryCab& cab) {
    auto node = NodeRegistry::withBuiltins().create("hep.cabsim", {});
    node->prepare({kFactoryRate, kFactoryFrames});
    const auto& d = node->descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) {
        node->setParam(p, p < cab.params.size() ? cab.params[p] : d.params[p].defaultValue);
    }
    node->reset();
    std::vector<float> in(kFactoryFrames, 0.0f), out(kFactoryFrames, 0.0f);
    in[0] = 1.0f;
    const float* ip[1] = {in.data()};
    float* op[1] = {out.data()};
    ProcessContext ctx{};
    ctx.frames = kFactoryFrames;
    node->process(ctx, {ip, 1}, {op, 1});

    offline::AudioFile wav;
    wav.sampleRate = static_cast<std::uint32_t>(kFactoryRate);
    wav.channels = {std::move(out)};
    const auto tmp = std::filesystem::temp_directory_path() / "hephaestus-factory-ir.wav";
    offline::writeWav(tmp.string(), wav, offline::SampleFormat::Float32);
    auto bytes = readBytes(tmp.string());
    std::filesystem::remove(tmp);
    return bytes;
}

int importFactory(control::AssetStore& store) {
    int status = kExitOk;
    for (const FactoryCab& cab : kFactoryCabs) {
        const auto r = store.import(cab.file, renderCab(cab), {cab.category, "Hephaestus", {}});
        if (r.ok) {
            std::cout << control::assetInfoJson(r.info) << "\n";
        } else {
            std::cerr << cab.file << ": " << r.code << ": " << r.message << "\n";
            status = kExitInvalid;
        }
    }
    return status;
}

} // namespace

int cmdAsset(const Args& args) {
    const auto& pos = args.positional();
    const bool known = !pos.empty() && (pos[0] == "import" || pos[0] == "list" || pos[0] == "factory");
    if (!known || (pos[0] == "import" && pos.size() < 2)) {
        throw std::invalid_argument(
            "usage: dsp-cli asset import <file>... [--category cabinets/guitar/4x12] [--collection NAME] | asset list | asset factory [--assets DIR]");
    }
    const auto store = openAssets(args, nullptr, true);
    if (pos[0] == "import") {
        return importFiles(*store, {pos.begin() + 1, pos.end()}, {args.text("category", ""), args.text("collection", ""), {}});
    }
    if (pos[0] == "factory") return importFactory(*store);
    for (const auto& info : store->list()) std::cout << control::assetInfoJson(info) << "\n";
    return kExitOk;
}

} // namespace hep::cli
