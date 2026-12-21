#pragma once

// Validation of a parsed .nam document BEFORE NeuralAmpModelerCore sees it.
//
// NAM core trusts its input: it reads weights through unchecked iterators, so a
// file with too few weights reads past the end of the vector, and absurd sizes
// (channels, dilations) make it allocate without bound. This check recomputes,
// from the config alone, how many weights the model will consume and bounds
// every size, so NAM core only ever receives files it can load safely.
//
// Supported: "WaveNet" (A1 and A2 layer options: bottleneck, per-layer kernel
// sizes, gating/blending, grouped convs, layer1x1/head1x1, FiLM, head conv,
// post-stack head) and "SlimmableContainer" of such WaveNets. Rejected on
// purpose: condition_dsp (its prewarm allocates, so reset() would not be
// real-time safe), in-layer "slimmable" WaveNets (their model swap takes a
// lock on the audio thread), LSTM/ConvNet/Linear/Sequential (not A1/A2).

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>

namespace hep::dsp::nam_check {

struct Limits {
    static constexpr int kMaxChannels = 256;
    static constexpr int kMaxKernel = 128;
    static constexpr int kMaxDilation = 1 << 16;
    static constexpr std::size_t kMaxLayers = 256;
    static constexpr std::size_t kMaxLayerArrays = 16;
    static constexpr std::size_t kMaxSubmodels = 16;
    static constexpr long kMaxReceptiveField = 1 << 20;
    static constexpr std::size_t kMaxWeights = std::size_t{1} << 24;
    static constexpr double kMinSampleRate = 8000.0;
    static constexpr double kMaxSampleRate = 384000.0;
};

struct Summary {
    bool a2 = false;              // uses A2-era options (or is a SlimmableContainer)
    bool sampleRateKnown = false; // "sample_rate" present
    double sampleRate = 48000.0;
};

// Number of weights a WaveNet "config" object consumes (any condition_dsp has
// its own weights and is not counted). Throws std::runtime_error with a
// readable message on an invalid or out-of-limits config.
std::size_t expectedWaveNetWeights(const nlohmann::json& config);

// Validates a whole .nam document (recursing into container submodels).
// Returns an empty string when NAM core can load it safely, else the reason.
std::string check(const nlohmann::json& root, Summary& summary);

} // namespace hep::dsp::nam_check
