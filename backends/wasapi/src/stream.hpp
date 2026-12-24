#pragma once

#include "hep/audio/audio_system.hpp"

#include <memory>

namespace hep::wasapi::detail {

// Opens config.device (a render endpoint, or "pair:<capture>|<render>") in
// exclusive mode at config.sampleRate. Throws std::runtime_error with the
// reason a player can act on. Exclusive mode changes no device setting, so
// there is nothing to restore.
class WasapiStream final : public audio::AudioStream {
public:
    WasapiStream(const audio::StreamConfig& config, audio::AudioCallback& callback);
    ~WasapiStream() override;

    void start() override;
    void stop() noexcept override;
    std::uint32_t bufferFrames() const noexcept override;
    std::uint32_t maxFrames() const noexcept override;
    double sampleRate() const noexcept override;
    audio::StreamStatus status() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hep::wasapi::detail
