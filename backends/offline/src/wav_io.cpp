#include "hep/offline/wav_io.hpp"
#include "hep/offline/pcm.hpp"

#define DR_WAV_IMPLEMENTATION
#include <dr_wav.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>

namespace hep::offline {
namespace {

struct WavCloser {
    void operator()(drwav* w) const noexcept { drwav_uninit(w); }
};
using WavHandle = std::unique_ptr<drwav, WavCloser>;

// Header values are untrusted: refuse files that would need an absurd buffer.
constexpr std::uint64_t kMaxSamples = std::uint64_t{1} << 28; // 268M samples ≈ 1 GiB of float

void validate(const AudioFile& audio) {
    if (audio.channels.empty() || audio.sampleRate == 0) {
        throw std::runtime_error("writeWav: no channels or sample rate is 0");
    }
    for (const auto& ch : audio.channels) {
        if (ch.size() != audio.channels.front().size()) {
            throw std::runtime_error("writeWav: channels have different lengths");
        }
    }
}

// Interleaves into raw little-endian bytes in the requested format.
std::vector<std::uint8_t> interleave(const AudioFile& audio, SampleFormat format) {
    const std::size_t frames = audio.numFrames();
    const std::size_t chans = audio.numChannels();
    const std::size_t bytesPerSample = format == SampleFormat::Float32 ? 4 : format == SampleFormat::Pcm24 ? 3 : 2;
    std::vector<std::uint8_t> bytes(frames * chans * bytesPerSample);
    std::uint8_t* p = bytes.data();
    for (std::size_t f = 0; f < frames; ++f) {
        for (std::size_t c = 0; c < chans; ++c) {
            const float x = audio.channels[c][f];
            if (format == SampleFormat::Float32) {
                std::memcpy(p, &x, 4);
            } else if (format == SampleFormat::Pcm24) {
                const auto v = static_cast<std::uint32_t>(floatToPcm24(x));
                p[0] = static_cast<std::uint8_t>(v & 0xFFu);
                p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
                p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
            } else {
                const auto v = static_cast<std::uint16_t>(floatToPcm16(x));
                p[0] = static_cast<std::uint8_t>(v & 0xFFu);
                p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
            }
            p += bytesPerSample;
        }
    }
    return bytes;
}

} // namespace

namespace {

// Reads an opened WAV into planar float channels. `what` names it in errors.
// `wav` owns the struct; the handle uninitialises it first (declared after).
// `maxSamples` bounds the buffer a header may ask for.
AudioFile readOpened(std::unique_ptr<drwav> wav, const std::string& what, std::uint64_t maxSamples = kMaxSamples) {
    const WavHandle handle(wav.get());
    const std::string path = what;
    const std::uint32_t chans = handle->channels;
    const auto frames = static_cast<std::size_t>(handle->totalPCMFrameCount);
    if (chans == 0 || handle->sampleRate == 0) {
        throw std::runtime_error("WAV file '" + path + "' has no channels or sample rate");
    }

    if (static_cast<std::uint64_t>(handle->totalPCMFrameCount) * chans > maxSamples) {
        throw std::runtime_error("WAV file '" + path + "' is too large");
    }
    std::vector<float> interleaved(frames * chans);
    const auto read = static_cast<std::size_t>(drwav_read_pcm_frames_f32(handle.get(), frames, interleaved.data()));
    if (read != frames) {
        throw std::runtime_error("WAV file '" + path + "' is truncated");
    }

    AudioFile audio;
    audio.sampleRate = handle->sampleRate;
    audio.channels.assign(chans, std::vector<float>(frames));
    for (std::size_t f = 0; f < frames; ++f) {
        for (std::uint32_t c = 0; c < chans; ++c) {
            audio.channels[c][f] = interleaved[f * chans + c];
        }
    }
    return audio;
}

} // namespace

AudioFile readWav(const std::string& path) {
    auto wav = std::make_unique<drwav>();
    if (!drwav_init_file(wav.get(), path.c_str(), nullptr)) {
        throw std::runtime_error("cannot open WAV file '" + path + "'");
    }
    return readOpened(std::move(wav), path);
}

AudioFile decodeWav(const void* data, std::size_t size, const WavLimits& limits) {
    auto wav = std::make_unique<drwav>();
    if (size == 0 || !drwav_init_memory(wav.get(), data, size, nullptr)) {
        throw std::runtime_error("not a WAV file");
    }
    if (wav->channels > limits.maxChannels) {
        drwav_uninit(wav.get());
        throw std::runtime_error("too many channels (" + std::to_string(wav->channels) + ")");
    }
    if (limits.maxSeconds > 0.0 && wav->sampleRate > 0 &&
        static_cast<double>(wav->totalPCMFrameCount) > limits.maxSeconds * wav->sampleRate) {
        drwav_uninit(wav.get());
        throw std::runtime_error("longer than " + std::to_string(static_cast<int>(limits.maxSeconds)) + " s");
    }
    // A header cannot claim more samples than the bytes can hold (4-bit ADPCM packs two per byte).
    const std::uint64_t bound = std::min<std::uint64_t>(kMaxSamples, std::uint64_t{size} * 2);
    return readOpened(std::move(wav), "in memory", bound);
}

void writeWav(const std::string& path, const AudioFile& audio, SampleFormat format) {
    validate(audio);
    drwav_data_format fmt{};
    fmt.container = drwav_container_riff;
    fmt.format = format == SampleFormat::Float32 ? DR_WAVE_FORMAT_IEEE_FLOAT : DR_WAVE_FORMAT_PCM;
    fmt.channels = audio.numChannels();
    fmt.sampleRate = audio.sampleRate;
    fmt.bitsPerSample = format == SampleFormat::Float32 ? 32 : format == SampleFormat::Pcm24 ? 24 : 16;

    const std::vector<std::uint8_t> bytes = interleave(audio, format);
    auto wav = std::make_unique<drwav>();
    if (!drwav_init_file_write(wav.get(), path.c_str(), &fmt, nullptr)) {
        throw std::runtime_error("cannot create WAV file '" + path + "'");
    }
    WavHandle handle(wav.get());
    if (drwav_write_pcm_frames(handle.get(), audio.numFrames(), bytes.data()) != audio.numFrames()) {
        throw std::runtime_error("failed writing WAV file '" + path + "'");
    }
    // drwav_uninit finalises the header and flushes: check it explicitly.
    if (drwav_uninit(handle.release()) != DRWAV_SUCCESS) {
        throw std::runtime_error("failed finalising WAV file '" + path + "'");
    }
}

} // namespace hep::offline
