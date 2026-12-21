#include "asset_decode.hpp"
#include "json_limits.hpp"

#include "hep/dsp/impulse.hpp"
#include "hep/dsp/nam_model_check.hpp"
#include "hep/offline/wav_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <utility>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace hep::control::detail {

namespace {

using json = nlohmann::json;

constexpr std::uint32_t kMaxIrChannels = 2;
constexpr double kMinRate = 8000.0;
constexpr double kMaxRate = 384000.0;
constexpr float kSilentPeak = 1e-6f;
constexpr double kNamDefaultRate = 48000.0;
constexpr std::size_t kMaxNameBytes = 120;
constexpr std::size_t kMaxMetadataString = 200;
// IR magnitude response for the UI: log-spaced points, file rate.
constexpr std::size_t kResponsePoints = 96;
constexpr double kResponseMinHz = 20.0;
constexpr double kResponseMaxHz = 20000.0;
// NAM files are flat: a config and one weights array (big A2 models hold a few
// million numbers). The DOM costs ~16 bytes a value, so 8M values ≈ 128 MB.
constexpr std::size_t kNamMaxDepth = 32;
constexpr std::size_t kNamMaxValues = 8'000'000;

// Scalar metadata a NAM file may carry and the UI shows; anything else is ignored.
constexpr std::array<const char*, 10> kNamMetadataKeys = {
    "name", "modeled_by", "gear_make", "gear_model", "gear_type", "tone_type",
    "loudness", "gain", "input_level_dbu", "output_level_dbu"};

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

Decoded failure(std::string message) {
    Decoded d;
    d.error = std::move(message);
    return d;
}

Decoded decodeIr(std::span<const std::uint8_t> bytes, double maxSeconds) {
    offline::AudioFile audio;
    try {
        audio = offline::decodeWav(bytes.data(), bytes.size(), {2, maxSeconds});
    } catch (const std::runtime_error& e) {
        return failure(std::string("not a readable WAV file: ") + e.what());
    }
    const double rate = audio.sampleRate;
    if (audio.numChannels() == 0 || audio.numChannels() > kMaxIrChannels) return failure("an IR must be mono or stereo");
    if (rate < kMinRate || rate > kMaxRate) return failure("unsupported sample rate");
    if (audio.numFrames() == 0) return failure("the IR is empty");
    const double seconds = audio.numFrames() / rate;
    if (seconds > maxSeconds) return failure("the IR is longer than " + std::to_string(static_cast<int>(maxSeconds)) + " s");
    float peak = 0.0f;
    for (const auto& c : audio.channels) {
        for (const float v : c) {
            if (!std::isfinite(v)) return failure("the IR contains invalid samples");
            peak = std::max(peak, std::fabs(v));
        }
    }
    if (peak < kSilentPeak) return failure("the IR is silent");

    Decoded d;
    auto asset = std::make_shared<Asset>();
    asset->kind = AssetKind::ImpulseResponse;
    asset->impulse.sampleRate = rate;
    asset->impulse.channels = std::move(audio.channels);
    d.info.kind = AssetKind::ImpulseResponse;
    d.info.sampleRate = rate;
    d.info.channels = static_cast<std::uint32_t>(asset->impulse.channels.size());
    d.info.seconds = seconds;
    d.asset = std::move(asset);
    return d;
}

constexpr int kMaxContainerNesting = 2;

std::string namShapeError(const json& doc, int nesting = 0);

// A2 "SlimmableContainer": the weights live in config.submodels[].model, each a model of its own.
std::string containerShapeError(const json& config, int nesting) {
    if (nesting >= kMaxContainerNesting) return "containers nested too deeply";
    const auto subs = config.find("submodels");
    if (subs == config.end() || !subs->is_array() || subs->empty()) return "a container needs 'config.submodels'";
    for (const json& sub : *subs) {
        const auto model = sub.is_object() ? sub.find("model") : sub.end();
        if (!sub.is_object() || model == sub.end()) return "a submodel needs a 'model'";
        if (std::string err = namShapeError(*model, nesting + 1); !err.empty()) return "submodel: " + err;
    }
    return {};
}

// Shape checks only: NAM itself validates the architecture when a node loads it.
std::string namShapeError(const json& doc, int nesting) {
    if (!doc.is_object()) return "a NAM model must be a JSON object";
    const auto arch = doc.find("architecture");
    if (arch == doc.end() || !arch->is_string() || arch->get<std::string>().empty()) return "missing 'architecture'";
    const auto config = doc.find("config");
    if (config == doc.end() || !config->is_object()) return "missing 'config'";
    if (arch->get<std::string>() == "SlimmableContainer") return containerShapeError(*config, nesting);
    const auto weights = doc.find("weights");
    if (weights == doc.end() || !weights->is_array() || weights->empty()) return "missing 'weights'";
    if (!std::all_of(weights->begin(), weights->end(), [](const json& w) { return w.is_number(); })) {
        return "'weights' must be numbers";
    }
    const auto rate = doc.find("sample_rate");
    if (rate != doc.end() && (!rate->is_number() || rate->get<double>() < kMinRate || rate->get<double>() > kMaxRate)) {
        return "invalid 'sample_rate'";
    }
    return {};
}

json namMetadata(const json& doc) {
    json meta = {{"architecture", doc["architecture"]}};
    if (const auto v = doc.find("version"); v != doc.end() && v->is_string()) meta["version"] = *v;
    const auto m = doc.find("metadata");
    if (m == doc.end() || !m->is_object()) return meta;
    for (const char* key : kNamMetadataKeys) {
        const auto it = m->find(key);
        if (it == m->end()) continue;
        if (it->is_number() && std::isfinite(it->get<double>())) meta[key] = *it;
        if (it->is_string() && it->get<std::string>().size() <= kMaxMetadataString) meta[key] = *it;
    }
    return meta;
}

Decoded decodeNam(std::span<const std::uint8_t> bytes) {
    std::string text(bytes.begin(), bytes.end());
    if (!jsonShapeWithin(text, {kNamMaxDepth, kNamMaxValues})) return failure("not a JSON file, or nested too deeply");
    const json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded()) return failure("not a JSON file");
    if (const std::string err = namShapeError(doc); !err.empty()) return failure("not a NAM model: " + err);
    // The engine's own check (weights count, sizes, supported architectures):
    // a model that would not load in a block does not enter the library.
    dsp::nam_check::Summary summary;
    if (const std::string err = dsp::nam_check::check(doc, summary); !err.empty()) return failure("unsupported NAM model: " + err);

    Decoded d;
    auto asset = std::make_shared<Asset>();
    asset->kind = AssetKind::NamModel;
    asset->nam.json = std::move(text);
    d.info.kind = AssetKind::NamModel;
    const auto rate = doc.find("sample_rate");
    d.info.sampleRate = rate != doc.end() ? rate->get<double>() : kNamDefaultRate;
    d.info.metadataJson = namMetadata(doc).dump();
    d.asset = std::move(asset);
    return d;
}

} // namespace

std::optional<AssetKind> kindFromName(std::string_view fileName) {
    const std::string name = lower(fileName);
    const auto endsWith = [&](std::string_view ext) { return name.size() > ext.size() && name.ends_with(ext); };
    if (endsWith(".wav")) return AssetKind::ImpulseResponse;
    if (endsWith(".nam")) return AssetKind::NamModel;
    return std::nullopt;
}

namespace {

// One UTF-8 sequence at `s[i]`: its code point and length, or length 0 if malformed.
std::pair<char32_t, std::size_t> decodeUtf8(std::string_view s, std::size_t i) {
    const auto b = [&](std::size_t k) { return static_cast<unsigned char>(s[i + k]); };
    const unsigned char c = b(0);
    std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xe ? 3 : (c >> 3) == 0x1e ? 4 : 0;
    if (n == 0 || i + n > s.size()) return {0, 0};
    char32_t cp = n == 1 ? c : c & (0x7f >> n);
    for (std::size_t k = 1; k < n; ++k) {
        if ((b(k) & 0xc0) != 0x80) return {0, 0};
        cp = (cp << 6) | (b(k) & 0x3f);
    }
    const char32_t minimum[] = {0, 0, 0x80, 0x800, 0x10000};
    if (cp < minimum[n] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return {0, 0}; // overlong, surrogate
    return {cp, n};
}

// Controls (C0, DEL, C1) and the invisible direction marks that can make a
// name read differently from what it is ("evil\u202Evaw.wav").
bool hiddenCodePoint(char32_t cp) {
    return cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) || cp == 0x061c || cp == 0x200e || cp == 0x200f ||
           (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069);
}

} // namespace

std::string cleanText(std::string_view raw) {
    std::string out;
    for (std::size_t i = 0; i < raw.size();) {
        const auto [cp, n] = decodeUtf8(raw, i);
        if (n == 0) { // invalid byte: dropped
            ++i;
            continue;
        }
        if (out.size() + n > kMaxNameBytes) break; // whole characters only
        if (!hiddenCodePoint(cp)) out.append(raw.substr(i, n));
        i += n;
    }
    const auto first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return out.substr(first, out.find_last_not_of(' ') - first + 1);
}

std::map<std::string, std::string> cleanOrigin(const std::map<std::string, std::string>& raw) {
    static constexpr std::array<std::string_view, 5> kKeys = {"source", "url", "creator", "license", "title"};
    std::map<std::string, std::string> out;
    for (const std::string_view key : kKeys) {
        const auto it = raw.find(std::string(key));
        if (it == raw.end()) continue;
        std::string value = cleanText(it->second);
        if (key == "url" && (value.rfind("https://", 0) != 0 || value.find(' ') != std::string::npos)) continue;
        if (!value.empty()) out.emplace(key, std::move(value));
    }
    return out;
}

std::string displayName(std::string_view raw) {
    const auto slash = raw.find_last_of("/\\");
    if (slash != std::string_view::npos) raw.remove_prefix(slash + 1);
    std::string out = cleanText(raw);
    return out.empty() ? "untitled" : out;
}

std::string irMetadataJson(const ImpulseResponseData& ir) {
    const double maxHz = std::min(kResponseMaxHz, 0.45 * ir.sampleRate);
    std::vector<double> power(kResponsePoints, 0.0);
    std::vector<float> hz;
    for (const auto& ch : ir.channels) { // mean power of the channels: one curve
        const auto r = dsp::impulseMagnitudeResponse(ch.data(), ch.size(), ir.sampleRate, kResponsePoints, kResponseMinHz, maxHz);
        hz = r.frequencies;
        for (std::size_t i = 0; i < kResponsePoints; ++i) power[i] += std::pow(10.0, static_cast<double>(r.magnitudeDb[i]) / 10.0) / static_cast<double>(ir.channels.size());
    }
    json db = json::array();
    for (const double p : power) db.push_back(std::round(10.0 * std::log10(std::max(p, 1e-12)) * 10.0) / 10.0); // 0.1 dB
    return json{{"response", {{"minHz", kResponseMinHz}, {"maxHz", maxHz}, {"db", std::move(db)}}}}.dump();
}

Decoded decodeAsset(AssetKind kind, std::span<const std::uint8_t> bytes, double maxIrSeconds) {
    return kind == AssetKind::ImpulseResponse ? decodeIr(bytes, maxIrSeconds) : decodeNam(bytes);
}

} // namespace hep::control::detail
