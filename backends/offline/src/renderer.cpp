#include "hep/offline/renderer.hpp"

#include <algorithm>
#include <stdexcept>

namespace hep::offline {

AudioFile render(Engine& engine, const AudioFile& input, const RenderOptions& options) {
    if (options.blockPattern.empty() ||
        std::find(options.blockPattern.begin(), options.blockPattern.end(), 0u) != options.blockPattern.end()) {
        throw std::invalid_argument("render: block pattern must be non-empty and contain no zero");
    }
    if (options.numOutputs == 0 || options.numOutputs > kMaxGraphPorts || input.numChannels() > kMaxGraphPorts) {
        throw std::invalid_argument("render: channel count out of range");
    }

    const std::uint64_t total64 = std::uint64_t{input.numFrames()} + options.tailFrames;
    if (total64 > UINT32_MAX) {
        throw std::invalid_argument("render: input plus tail is too long");
    }
    const auto total = static_cast<std::uint32_t>(total64);

    // Inputs padded with silence for the tail.
    std::vector<std::vector<float>> in(input.numChannels(), std::vector<float>(total, 0.0f));
    for (std::uint32_t c = 0; c < input.numChannels(); ++c) {
        std::copy(input.channels[c].begin(), input.channels[c].end(), in[c].begin());
    }

    AudioFile out;
    out.sampleRate = input.sampleRate;
    out.channels.assign(options.numOutputs, std::vector<float>(total, 0.0f));

    std::vector<const float*> inPtrs(in.size());
    std::vector<float*> outPtrs(out.channels.size());
    std::size_t patternIndex = 0;
    for (std::uint32_t pos = 0; pos < total;) {
        const std::uint32_t n = std::min(options.blockPattern[patternIndex], total - pos);
        patternIndex = (patternIndex + 1) % options.blockPattern.size();
        for (std::size_t c = 0; c < in.size(); ++c) {
            inPtrs[c] = in[c].data() + pos;
        }
        for (std::size_t c = 0; c < out.channels.size(); ++c) {
            outPtrs[c] = out.channels[c].data() + pos;
        }
        engine.process(inPtrs.data(), static_cast<std::uint32_t>(inPtrs.size()), outPtrs.data(),
                       static_cast<std::uint32_t>(outPtrs.size()), n, true);
        engine.collectGarbage();
        pos += n;
    }
    return out;
}

} // namespace hep::offline
