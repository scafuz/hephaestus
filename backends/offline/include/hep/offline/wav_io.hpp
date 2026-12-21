#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hep::offline {

// Planar multichannel audio held in memory.
struct AudioFile {
    std::uint32_t sampleRate = 0;
    std::vector<std::vector<float>> channels; // all the same length

    std::uint32_t numChannels() const noexcept { return static_cast<std::uint32_t>(channels.size()); }
    std::uint32_t numFrames() const noexcept {
        return channels.empty() ? 0 : static_cast<std::uint32_t>(channels.front().size());
    }
};

enum class SampleFormat { Float32, Pcm16, Pcm24 };

// Reads PCM 8/16/24/32-bit or float WAV, any channel count. Throws std::runtime_error.
AudioFile readWav(const std::string& path);

// What an untrusted header may ask for, checked before any sample is decoded.
struct WavLimits {
    std::uint32_t maxChannels = 0xFFFFFFFFu;
    double maxSeconds = 0.0; // 0: only the general size bound
};

// Same, from bytes in memory (an uploaded file). Throws std::runtime_error.
AudioFile decodeWav(const void* data, std::size_t size, const WavLimits& limits = {});

// Throws std::runtime_error (I/O failure, empty or ragged channels).
void writeWav(const std::string& path, const AudioFile& audio, SampleFormat format);

} // namespace hep::offline
