#include "duplex.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

namespace hep::alsa {
namespace {

constexpr int kAgainRetries = 64;  // -EAGAIN (or 0 frames) in a row before giving up on a period
constexpr int kResumeRetries = 20; // -EAGAIN from resume, about 20 × 50 ms
constexpr auto kResumeWait = std::chrono::milliseconds(50);

bool isSuspend(long e) noexcept {
#if defined(ESTRPIPE) // Linux; the loop is also built and tested where it does not exist
    return e == -ESTRPIPE;
#else
    (void)e;
    return false;
#endif
}
bool isXrun(long e) noexcept { return e == -EPIPE || isSuspend(e); }

} // namespace

Duplex::Duplex(Pcm* capture, PcmFormat captureFormat, Pcm& playback, PcmFormat playbackFormat,
               audio::AudioCallback& callback)
    : capture_(capture), captureFormat_(captureFormat), playback_(playback), playbackFormat_(playbackFormat),
      callback_(callback) {
    if (capture_ == nullptr) captureFormat_ = {0, playbackFormat.format, playbackFormat.periodFrames, 0};
}

std::string Duplex::start() {
    const std::uint32_t period = playbackFormat_.periodFrames;
    if (period == 0) return "the period size is zero";
    if (playbackFormat_.channels == 0) return "the device has no outputs";
    if (playbackFormat_.periods < 2) return "playback needs at least two periods";
    if (capture_ != nullptr && captureFormat_.periodFrames != period) return "capture and playback periods differ";
    if (capture_ != nullptr && captureFormat_.channels == 0) return "the device has no inputs";
    alive_ = true;
    recoveriesInARow_ = 0;

    const std::uint32_t inCh = captureFormat_.channels;
    const std::uint32_t outCh = playbackFormat_.channels;
    captureBytes_.assign(static_cast<std::size_t>(inCh) * period * audio::bytesPerSample(captureFormat_.format), 0);
    playbackBytes_.assign(static_cast<std::size_t>(outCh) * period * audio::bytesPerSample(playbackFormat_.format), 0);
    inputs_.assign(static_cast<std::size_t>(inCh) * period, 0.0f);
    outputs_.assign(static_cast<std::size_t>(outCh) * period, 0.0f);
    inputPtrs_.resize(inCh);
    outputPtrs_.resize(outCh);
    for (std::uint32_t c = 0; c < inCh; ++c) inputPtrs_[c] = inputs_.data() + static_cast<std::size_t>(c) * period;
    for (std::uint32_t c = 0; c < outCh; ++c) outputPtrs_[c] = outputs_.data() + static_cast<std::size_t>(c) * period;

    if (capture_ != nullptr) {
        const int r = capture_->link(playback_);
        linked_ = r >= 0 || r == -EALREADY;
    }
    if (!restart()) return "the device did not start";
    return {};
}

// Prepared, playback queued with silence, then running. Also after an xrun.
bool Duplex::restart() noexcept {
    if (capture_ != nullptr && capture_->prepare() < 0) return false;
    if (playback_.prepare() < 0) return false;
    if (!queueSilence()) return false;
    if (capture_ != nullptr && !linked_ && capture_->start() < 0) return false;
    return playback_.start() >= 0; // linked: starts capture too
}

bool Duplex::queueSilence() noexcept {
    std::memset(playbackBytes_.data(), 0, playbackBytes_.size());
    for (std::uint32_t i = 0; i < playbackFormat_.periods; ++i) {
        if (playback_.write(playbackBytes_.data(), playbackFormat_.periodFrames) < 0) return false;
    }
    return true;
}

bool Duplex::recoverOrFail(long error) noexcept {
    if (!isXrun(error)) {
        alive_ = false;
        return false;
    }
    overloads_.fetch_add(1, std::memory_order_relaxed);
    if (++recoveriesInARow_ > kMaxRecoveriesInARow) {
        alive_ = false;
        return false;
    }
    if (isSuspend(error)) resumeAfterSuspend();
    if (capture_ != nullptr) capture_->drop();
    playback_.drop();
    if (restart()) return true;
    alive_ = false;
    return false;
}

// Not real time any more: the system was asleep. Linked streams resume as one.
void Duplex::resumeAfterSuspend() noexcept {
    Pcm* const pcms[] = {&playback_, linked_ ? nullptr : capture_};
    for (Pcm* pcm : pcms) {
        if (pcm == nullptr) continue;
        for (int i = 0; i < kResumeRetries && pcm->resume() == -EAGAIN; ++i) std::this_thread::sleep_for(kResumeWait);
    }
}

// A whole period in or out; false on an xrun or a fatal error (alive_ tells which).
bool Duplex::transfer(bool reading) noexcept {
    const std::uint32_t frames = playbackFormat_.periodFrames;
    const std::uint32_t frameBytes = reading ? captureFormat_.channels * audio::bytesPerSample(captureFormat_.format)
                                             : playbackFormat_.channels * audio::bytesPerSample(playbackFormat_.format);
    std::uint8_t* base = reading ? captureBytes_.data() : playbackBytes_.data();
    std::uint32_t done = 0;
    int retries = 0;
    while (done < frames) {
        std::uint8_t* at = base + static_cast<std::size_t>(done) * frameBytes;
        const long n = reading ? capture_->read(at, frames - done) : playback_.write(at, frames - done);
        if (n > 0) {
            done += static_cast<std::uint32_t>(n);
            retries = 0;
            continue;
        }
        if (n == -EINTR) continue; // a signal, not a fault
        if ((n == 0 || n == -EAGAIN) && ++retries < kAgainRetries) continue;
        recoverOrFail(n < 0 ? n : -EIO);
        return false;
    }
    return true;
}

bool Duplex::runPeriod() noexcept {
    if (!alive_) return false;
    const std::uint32_t frames = playbackFormat_.periodFrames;
    if (capture_ != nullptr) {
        if (!transfer(true)) return alive_.load();
        for (std::uint32_t c = 0; c < captureFormat_.channels; ++c) {
            audio::toFloat(captureFormat_.format,
                           captureBytes_.data() + static_cast<std::size_t>(c) * audio::bytesPerSample(captureFormat_.format),
                           captureFormat_.channels, inputs_.data() + static_cast<std::size_t>(c) * frames, frames);
        }
    }
    const auto started = std::chrono::steady_clock::now();
    callback_.process(inputPtrs_.data(), captureFormat_.channels, outputPtrs_.data(), playbackFormat_.channels, frames);
    const auto ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
    if (ns > maxCallbackNs_.load(std::memory_order_relaxed)) maxCallbackNs_.store(ns, std::memory_order_relaxed);
    callbacks_.fetch_add(1, std::memory_order_relaxed);
    for (std::uint32_t c = 0; c < playbackFormat_.channels; ++c) {
        audio::fromFloat(outputs_.data() + static_cast<std::size_t>(c) * frames, frames, playbackFormat_.format,
                         playbackBytes_.data() + static_cast<std::size_t>(c) * audio::bytesPerSample(playbackFormat_.format),
                         playbackFormat_.channels);
    }
    if (!transfer(false)) return alive_.load();
    recoveriesInARow_ = 0;
    return true;
}

void Duplex::stop() noexcept {
    if (capture_ != nullptr) capture_->drop();
    playback_.drop();
    if (linked_ && capture_ != nullptr) capture_->unlink();
    linked_ = false;
}

audio::StreamStatus Duplex::status() {
    audio::StreamStatus s;
    s.callbacks = callbacks_.load(std::memory_order_relaxed);
    s.overloads = overloads_.load(std::memory_order_relaxed);
    s.maxCallbackUs = static_cast<double>(maxCallbackNs_.exchange(0, std::memory_order_relaxed)) / 1000.0;
    s.deviceAlive = alive_.load();
    return s;
}

} // namespace hep::alsa
