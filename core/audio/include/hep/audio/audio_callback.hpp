#pragma once

#include <cstdint>

namespace hep::audio {

// Implemented by hosts, called by device backends on the audio thread with
// planar float buffers, one per *device* channel. Must be real-time safe.
class AudioCallback {
public:
    AudioCallback() = default;
    virtual ~AudioCallback() = default;
    AudioCallback(const AudioCallback&) = delete;
    AudioCallback& operator=(const AudioCallback&) = delete;
    AudioCallback(AudioCallback&&) = delete;
    AudioCallback& operator=(AudioCallback&&) = delete;

    virtual void process(const float* const* inputs, std::uint32_t numInputs, float* const* outputs,
                         std::uint32_t numOutputs, std::uint32_t frames) noexcept = 0;
};

} // namespace hep::audio
