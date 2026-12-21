#include "hep/dsp/nam_model_check.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace hep::dsp::nam_check {

namespace {

using json = nlohmann::json;

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what); }

int intField(const json& obj, const char* key, int lo, int hi, const std::string& where) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) fail(where + ": \"" + key + "\" must be an integer");
    const auto v = it->get<long long>();
    if (v < lo || v > hi) {
        fail(where + ": \"" + key + "\" = " + std::to_string(v) + " is outside [" + std::to_string(lo) + ", " +
             std::to_string(hi) + "]");
    }
    return static_cast<int>(v);
}

int intFieldOr(const json& obj, const char* key, int fallback, int lo, int hi, const std::string& where) {
    return obj.contains(key) ? intField(obj, key, lo, hi, where) : fallback;
}

bool boolField(const json& obj, const char* key, const std::string& where) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) fail(where + ": \"" + key + "\" must be a boolean");
    return it->get<bool>();
}

std::size_t divided(int channels, int groups, const std::string& where) {
    if (channels % groups != 0) fail(where + ": channels not divisible by groups");
    return static_cast<std::size_t>(channels / groups);
}

// Weights of a grouped 1-D convolution (a 1×1 conv is kernel 1). The depthwise
// special case of NAM core (groups == in == out) stores the same count.
std::size_t convWeights(int in, int out, int kernel, bool bias, int groups, const std::string& where) {
    const std::size_t w = static_cast<std::size_t>(out) * divided(in, groups, where) * static_cast<std::size_t>(kernel);
    divided(out, groups, where);
    return w + (bias ? static_cast<std::size_t>(out) : 0u);
}

std::size_t filmWeights(const json& layer, const char* key, int cond, int dim, const std::string& where) {
    const auto it = layer.find(key);
    if (it == layer.end() || it->is_null() || (it->is_boolean() && !it->get<bool>())) return 0;
    if (!it->is_object()) fail(where + ": \"" + key + "\" must be an object");
    const std::string w = where + "." + key;
    if (it->contains("active") && !boolField(*it, "active", w)) return 0;
    const bool shift = it->contains("shift") ? boolField(*it, "shift", w) : true;
    const int groups = intFieldOr(*it, "groups", 1, 1, Limits::kMaxChannels, w);
    return convWeights(cond, (shift ? 2 : 1) * dim, 1, true, groups, w);
}

std::vector<bool> gatedPerLayer(const json& la, std::size_t layers, const std::string& where) {
    const auto parse = [&](const json& v) {
        if (!v.is_string()) fail(where + ": gating_mode entries must be strings");
        const auto s = v.get<std::string>();
        if (s == "none") return false;
        if (s == "gated" || s == "blended") return true;
        fail(where + ": unknown gating_mode \"" + s + "\"");
    };
    if (const auto it = la.find("gating_mode"); it != la.end()) {
        if (!it->is_array()) return std::vector<bool>(layers, parse(*it));
        if (it->size() != layers) fail(where + ": gating_mode size must match dilations");
        std::vector<bool> out;
        for (const auto& v : *it) out.push_back(parse(v));
        return out;
    }
    const bool gated = la.contains("gated") ? boolField(la, "gated", where) : false;
    return std::vector<bool>(layers, gated);
}

std::vector<int> kernelSizes(const json& la, std::size_t layers, const std::string& where) {
    if (la.contains("kernel_sizes")) {
        const auto& ks = la["kernel_sizes"];
        if (!ks.is_array() || ks.size() != layers) fail(where + ": kernel_sizes must match dilations");
        std::vector<int> out;
        for (const auto& k : ks) {
            if (!k.is_number_integer() || k.get<long long>() < 1 || k.get<long long>() > Limits::kMaxKernel) {
                fail(where + ": kernel_sizes entry out of range");
            }
            out.push_back(k.get<int>());
        }
        return out;
    }
    return std::vector<int>(layers, intField(la, "kernel_size", 1, Limits::kMaxKernel, where));
}

struct ArrayShape {
    int inputSize = 1;
    int channels = 1;
    int headSize = 1;   // head (rechannel) output channels
    int headInput = 1;  // head rechannel input: head1x1 out or bottleneck
    int condition = 1;  // condition_size
    long receptiveField = 0;
    bool a2 = false;
};

struct LayerOptions {
    int channels, bottleneck, cond, groupsInput, groupsMixin;
    bool l1Active;
    int l1Groups;
    bool h1Active;
    int h1Out, h1Groups;
};

std::size_t layerWeights(const json& la, const LayerOptions& o, int kernel, bool gated, const std::string& w) {
    const int z = gated ? 2 * o.bottleneck : o.bottleneck;
    std::size_t n = convWeights(o.channels, z, kernel, true, o.groupsInput, w);
    n += convWeights(o.cond, z, 1, false, o.groupsMixin, w);
    if (o.l1Active) n += convWeights(o.bottleneck, o.channels, 1, true, o.l1Groups, w);
    if (o.h1Active) n += convWeights(o.bottleneck, o.h1Out, 1, true, o.h1Groups, w);
    n += filmWeights(la, "conv_pre_film", o.cond, o.channels, w);
    n += filmWeights(la, "conv_post_film", o.cond, z, w);
    n += filmWeights(la, "input_mixin_pre_film", o.cond, o.cond, w);
    n += filmWeights(la, "input_mixin_post_film", o.cond, z, w);
    n += filmWeights(la, "activation_pre_film", o.cond, z, w);
    n += filmWeights(la, "activation_post_film", o.cond, o.bottleneck, w);
    if (o.l1Active) n += filmWeights(la, "layer1x1_post_film", o.cond, o.channels, w);
    if (o.h1Active) n += filmWeights(la, "head1x1_post_film", o.cond, o.h1Out, w);
    return n;
}

LayerOptions layerOptions(const json& la, ArrayShape& shape, const std::string& w) {
    constexpr int kMaxC = Limits::kMaxChannels;
    LayerOptions o{};
    o.channels = intField(la, "channels", 1, kMaxC, w);
    o.bottleneck = intFieldOr(la, "bottleneck", o.channels, 1, kMaxC, w);
    o.cond = intField(la, "condition_size", 1, Limits::kMaxChannels, w);
    o.groupsInput = intFieldOr(la, "groups_input", 1, 1, kMaxC, w);
    o.groupsMixin = intFieldOr(la, "groups_input_mixin", 1, 1, kMaxC, w);
    o.l1Active = true;
    o.l1Groups = 1;
    if (const auto it = la.find("layer1x1"); it != la.end()) {
        o.l1Active = boolField(*it, "active", w + ".layer1x1");
        o.l1Groups = intField(*it, "groups", 1, kMaxC, w + ".layer1x1");
    }
    if (!o.l1Active && o.bottleneck != o.channels) fail(w + ": bottleneck must equal channels without layer1x1");
    o.h1Active = false;
    o.h1Out = o.channels;
    o.h1Groups = 1;
    if (const auto it = la.find("head1x1"); it != la.end()) {
        o.h1Active = boolField(*it, "active", w + ".head1x1");
        o.h1Out = intField(*it, "out_channels", 1, kMaxC, w + ".head1x1");
        o.h1Groups = intField(*it, "groups", 1, kMaxC, w + ".head1x1");
    }
    shape.channels = o.channels;
    shape.condition = o.cond;
    shape.headInput = o.h1Active ? o.h1Out : o.bottleneck;
    return o;
}

std::size_t headRechannelWeights(const json& la, ArrayShape& shape, const std::string& w) {
    int kernel = 1;
    int dilation = 1;
    bool bias = false;
    if (const auto it = la.find("head"); it != la.end() && !it->is_null()) {
        if (!it->is_object()) fail(w + ": \"head\" must be an object");
        shape.headSize = intField(*it, "out_channels", 1, Limits::kMaxChannels, w + ".head");
        kernel = intField(*it, "kernel_size", 1, Limits::kMaxKernel, w + ".head");
        dilation = intFieldOr(*it, "head_dilation", 1, 1, Limits::kMaxDilation, w + ".head");
        bias = boolField(*it, "bias", w + ".head");
        shape.a2 = true;
    } else {
        shape.headSize = intField(la, "head_size", 1, Limits::kMaxChannels, w);
        bias = boolField(la, "head_bias", w);
    }
    shape.receptiveField += static_cast<long>(dilation) * (kernel - 1);
    return convWeights(shape.headInput, shape.headSize, kernel, bias, 1, w);
}

bool usesA2Options(const json& la) {
    for (const char* key : {"kernel_sizes", "bottleneck", "gating_mode", "layer1x1", "head1x1", "groups_input",
                            "groups_input_mixin", "conv_pre_film", "conv_post_film", "head"}) {
        if (la.contains(key)) return true;
    }
    return !la.value("activation", json()).is_string();
}

std::size_t layerArrayWeights(const json& la, ArrayShape& shape, const std::string& w) {
    if (!la.is_object()) fail(w + " must be an object");
    if (const auto it = la.find("slimmable"); it != la.end() && !it->is_null()) {
        fail(w + ": in-layer slimmable WaveNets are not supported (their model swap is not real-time safe)");
    }
    shape.inputSize = intField(la, "input_size", 1, Limits::kMaxChannels, w);
    const auto dil = la.find("dilations");
    if (dil == la.end() || !dil->is_array() || dil->empty() || dil->size() > Limits::kMaxLayers) {
        fail(w + ": \"dilations\" must be a non-empty array of at most " + std::to_string(Limits::kMaxLayers));
    }
    const std::size_t layers = dil->size();
    const LayerOptions o = layerOptions(la, shape, w);
    const auto kernels = kernelSizes(la, layers, w);
    const auto gated = gatedPerLayer(la, layers, w);
    if (la.contains("activation") && la["activation"].is_array() && la["activation"].size() != layers) {
        fail(w + ": activation array size must match dilations");
    }
    std::size_t n = convWeights(shape.inputSize, o.channels, 1, false, 1, w); // rechannel
    for (std::size_t i = 0; i < layers; ++i) {
        const auto& d = (*dil)[i];
        if (!d.is_number_integer() || d.get<long long>() < 1 || d.get<long long>() > Limits::kMaxDilation) {
            fail(w + ": dilation out of range");
        }
        shape.receptiveField += d.get<long>() * (kernels[i] - 1);
        n += layerWeights(la, o, kernels[i], gated[i], w + ".layer" + std::to_string(i));
    }
    n += headRechannelWeights(la, shape, w);
    shape.a2 = shape.a2 || usesA2Options(la);
    return n;
}

std::size_t postHeadWeights(const json& head, int inChannels, long& receptiveField) {
    const std::string w = "config.head";
    if (!head.is_object()) fail(w + " must be an object");
    const int channels = intField(head, "channels", 1, Limits::kMaxChannels, w);
    const int out = intField(head, "out_channels", 1, Limits::kMaxChannels, w);
    const auto ks = head.find("kernel_sizes");
    if (ks == head.end() || !ks->is_array() || ks->empty() || ks->size() > Limits::kMaxLayers) {
        fail(w + ": \"kernel_sizes\" must be a non-empty array");
    }
    std::size_t n = 0;
    int cin = inChannels;
    for (std::size_t i = 0; i < ks->size(); ++i) {
        const auto& k = (*ks)[i];
        if (!k.is_number_integer() || k.get<long long>() < 1 || k.get<long long>() > Limits::kMaxKernel) {
            fail(w + ": kernel size out of range");
        }
        const int cout = i + 1 == ks->size() ? out : channels;
        n += convWeights(cin, cout, k.get<int>(), true, 1, w);
        receptiveField += k.get<long>() - 1;
        cin = cout;
    }
    return n;
}

// `strict`: also require what NamProcessor needs (no condition_dsp, so the
// condition is the mono input itself).
std::size_t waveNetWeights(const json& config, bool& a2, bool strict) {
    if (!config.is_object()) fail("config must be an object");
    if (const auto it = config.find("condition_dsp"); strict && it != config.end() && !it->is_null()) {
        fail("config.condition_dsp is not supported (its prewarm allocates, so reset() would not be real-time safe)");
    }
    if (intFieldOr(config, "in_channels", 1, 1, 1, "config") != 1) fail("config.in_channels must be 1");
    if (!config.contains("head_scale") || !config["head_scale"].is_number()) fail("config.head_scale must be a number");
    const auto layers = config.find("layers");
    if (layers == config.end() || !layers->is_array() || layers->empty() ||
        layers->size() > Limits::kMaxLayerArrays) {
        fail("config.layers must be a non-empty array of at most " + std::to_string(Limits::kMaxLayerArrays));
    }
    std::size_t n = 0;
    ArrayShape prev{};
    long receptiveField = 0;
    for (std::size_t i = 0; i < layers->size(); ++i) {
        ArrayShape shape{};
        const std::string w = "config.layers[" + std::to_string(i) + "]";
        n += layerArrayWeights((*layers)[i], shape, w);
        if (strict && shape.condition != 1) fail(w + ": condition_size must be 1 (the mono input)");
        if (i == 0 && shape.inputSize != 1) fail(w + ": input_size must be 1 (mono)");
        if (i > 0 && shape.inputSize != prev.channels) fail(w + ": input_size must equal previous channels");
        if (i > 0 && shape.headInput != prev.headSize) fail(w + ": head input must equal previous head size");
        if (i > 0 && shape.channels != prev.headSize) fail(w + ": channels must equal previous head size");
        a2 = a2 || shape.a2;
        receptiveField += shape.receptiveField;
        prev = shape;
    }
    if (const auto head = config.find("head"); head != config.end() && !head->is_null()) {
        n += postHeadWeights(*head, prev.headSize, receptiveField);
        a2 = true;
        if (strict && (*head)["out_channels"].get<int>() != 1) fail("config.head must output 1 channel (mono)");
    } else if (strict && prev.headSize != 1) {
        fail("the last layer array must output 1 channel (mono)");
    }
    if (receptiveField > Limits::kMaxReceptiveField) fail("receptive field too large");
    return n + 1; // + head_scale
}

double readSampleRate(const json& root, Summary& summary) {
    const auto it = root.find("sample_rate");
    if (it == root.end() || it->is_null()) return 48000.0;
    if (!it->is_number()) fail("\"sample_rate\" must be a number");
    const double sr = it->get<double>();
    if (!(sr >= Limits::kMinSampleRate && sr <= Limits::kMaxSampleRate) || sr != std::floor(sr)) {
        fail("\"sample_rate\" must be a whole number of Hz between 8000 and 384000");
    }
    summary.sampleRateKnown = true;
    return sr;
}

void checkWeights(const json& root, std::size_t expected) {
    const auto it = root.find("weights");
    if (it == root.end() || !it->is_array()) fail("\"weights\" must be an array");
    if (it->size() != expected) {
        fail("weight count mismatch: the config needs " + std::to_string(expected) + " weights, the file has " +
             std::to_string(it->size()));
    }
    for (const auto& v : *it) {
        if (!v.is_number() || !std::isfinite(v.get<double>()) || std::fabs(v.get<double>()) > 3.0e38) {
            fail("\"weights\" must contain only finite numbers");
        }
    }
}

void checkModel(const json& root, Summary& summary, int depth);

void checkContainer(const json& root, Summary& summary, int depth) {
    if (depth > 0) fail("nested SlimmableContainer is not supported");
    const auto& config = root["config"];
    const auto subs = config.find("submodels");
    if (subs == config.end() || !subs->is_array() || subs->empty() || subs->size() > Limits::kMaxSubmodels) {
        fail("config.submodels must be a non-empty array of at most " + std::to_string(Limits::kMaxSubmodels));
    }
    if (const auto w = root.find("weights"); w != root.end() && !(w->is_array() && w->empty())) {
        fail("a SlimmableContainer has no top-level weights");
    }
    for (std::size_t i = 0; i < subs->size(); ++i) {
        const auto& entry = (*subs)[i];
        if (!entry.is_object() || !entry.contains("max_value") || !entry["max_value"].is_number() ||
            !entry.contains("model")) {
            fail("config.submodels[" + std::to_string(i) + "] needs \"max_value\" and \"model\"");
        }
        Summary sub{};
        checkModel(entry["model"], sub, depth + 1);
        if (sub.sampleRateKnown && summary.sampleRateKnown && sub.sampleRate != summary.sampleRate) {
            fail("submodel sample rate differs from the container's");
        }
    }
    summary.a2 = true;
}

void checkModel(const json& root, Summary& summary, int depth) {
    if (!root.is_object()) fail("a .nam document must be a JSON object");
    for (const char* key : {"version", "architecture"}) {
        if (!root.contains(key) || !root[key].is_string()) fail(std::string("\"") + key + "\" must be a string");
    }
    if (!root.contains("config") || !root["config"].is_object()) fail("\"config\" must be an object");
    summary.sampleRate = readSampleRate(root, summary);
    const auto arch = root["architecture"].get<std::string>();
    if (arch == "SlimmableContainer") return checkContainer(root, summary, depth);
    if (arch != "WaveNet") {
        fail("unsupported architecture \"" + arch + "\" (supported: WaveNet A1/A2, SlimmableContainer)");
    }
    const std::size_t expected = waveNetWeights(root["config"], summary.a2, true);
    if (expected > Limits::kMaxWeights) fail("model too large");
    checkWeights(root, expected);
}

} // namespace

std::size_t expectedWaveNetWeights(const nlohmann::json& config) {
    bool a2 = false;
    return waveNetWeights(config, a2, false);
}

std::string check(const nlohmann::json& root, Summary& summary) {
    try {
        checkModel(root, summary, 0);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

} // namespace hep::dsp::nam_check
