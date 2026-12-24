#pragma once

#include "hep/audio/audio_system.hpp"

#include <memory>

namespace hep::asio::detail {

// Opens config.device ("asio:<driver>"): loads the driver, sets the rate,
// creates buffers for every channel at the size closest to config.bufferFrames.
// Closing restores the driver's previous rate and unloads it. Throws
// std::runtime_error.
class AsioStream final : public audio::AudioStream {
public:
    AsioStream(const audio::StreamConfig& config, audio::AudioCallback& callback);
    ~AsioStream() override;

    void start() override;
    void stop() noexcept override;
    std::uint32_t bufferFrames() const noexcept override;
    std::uint32_t maxFrames() const noexcept override;
    double sampleRate() const noexcept override;
    audio::StreamStatus status() override;

    struct Impl; // public so the driver callbacks can reach the open stream

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace hep::asio::detail
