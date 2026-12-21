#pragma once

#include "hep/engine/engine.hpp"
#include "hep/offline/wav_io.hpp"

#include <cstdint>
#include <span>

namespace hep::offline {

struct RenderOptions {
    // Block sizes used in turn (e.g. {32} or {1, 7, 64, 13} to test variable
    // host quanta). Must not be empty and must not contain 0.
    std::span<const std::uint32_t> blockPattern;
    std::uint32_t numOutputs = 2;
    std::uint32_t tailFrames = 0; // silence appended to let tails ring out
};

// Runs the engine over the whole input, deterministically, without a device.
// Throws std::invalid_argument on invalid options.
AudioFile render(Engine& engine, const AudioFile& input, const RenderOptions& options);

} // namespace hep::offline
