#pragma once

// Helpers for single-node tests: prepare with defaults, run constant input.

#include "hep/engine/node.hpp"

#include <cstdint>
#include <vector>

namespace hep::test {

inline constexpr double kSr = 48000.0;
inline constexpr std::uint32_t kBlock = 64;

// prepare → all params at their default → reset.
inline void initNode(Node& node) {
    node.prepare({kSr, kBlock});
    const auto& d = node.descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node.setParam(p, d.params[p].defaultValue);
    node.reset();
}

// Runs a mono node on `frames` samples (rounded up to whole blocks) of
// constant `value`; returns its output.
inline std::vector<float> runMono(Node& node, float value, std::uint32_t frames) {
    std::vector<float> in(kBlock, value), out(kBlock), all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        node.process({kBlock}, {ip, 1}, {op, 1});
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

} // namespace hep::test
