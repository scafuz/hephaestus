#pragma once

// snd_pcm behind the duplex loop's Pcm interface, and the hw-parameter
// negotiation: interleaved access, the card's best integer format, the exact
// channel count and rate (no plug layer), the period as close as the card allows.
// Reads and writes wait at most kWaitMs for the device: a stopped clock ends
// the stream (-ETIMEDOUT) instead of blocking its thread for ever.

#include "duplex.hpp"

#include <alsa/asoundlib.h>

#include <memory>
#include <string>

namespace hep::alsa {

inline constexpr int kWaitMs = 1000;

struct PcmRequest {
    double sampleRate = 48000.0;
    std::uint32_t channels = 0;
    std::uint32_t periodFrames = 64;
    std::uint32_t periods = 2;
    bool exactPeriod = false; // capture must match the playback period exactly
};

class AlsaPcm final : public Pcm {
public:
    // Throws std::runtime_error with what the card refused.
    AlsaPcm(const std::string& device, snd_pcm_stream_t stream, const PcmRequest& request);
    ~AlsaPcm() override;

    const PcmFormat& format() const noexcept { return format_; }

    long read(void* interleaved, std::uint32_t frames) noexcept override;
    long write(const void* interleaved, std::uint32_t frames) noexcept override;
    int prepare() noexcept override;
    int start() noexcept override;
    int drop() noexcept override;
    int link(Pcm& other) noexcept override;
    int unlink() noexcept override;
    int resume() noexcept override;

private:
    void negotiate(const PcmRequest& request);

    snd_pcm_t* pcm_ = nullptr;
    std::string device_;
    bool capture_ = false;
    PcmFormat format_;
};

} // namespace hep::alsa
