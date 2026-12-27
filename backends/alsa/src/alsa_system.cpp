// The ALSA audio system: device list, and a full-duplex stream run by one
// real-time thread (SCHED_FIFO when the system allows it) around the duplex loop.

#include "hep/alsa/alsa.hpp"

#include "alsa_devices.hpp"
#include "alsa_pcm.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <string>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace hep::alsa {
namespace {

// SCHED_FIFO priority of the audio thread: the usual choice for audio (JACK,
// PipeWire), above ordinary real-time work, below the kernel's own critical threads.
constexpr int kRealtimePriority = 80;
constexpr std::uint32_t kPeriods = 2;

// Called on the audio thread itself, before its first period. Real time and
// locked memory as far as the system allows; says what it could not do. The
// ALSA backend runs in the device daemon and the Linux apps, never in a plugin
// host, so locking the whole process is ours to decide.
void becomeRealtime() {
    static std::atomic<bool> locked{false};
    if (!locked.exchange(true) && mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
        std::cerr << "alsa: memory not locked (" << std::strerror(errno) << "): raise memlock in limits.conf\n";
    }
    sched_param param{};
    param.sched_priority = kRealtimePriority;
    if (const int err = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param); err != 0) {
        std::cerr << "alsa: no real-time priority (" << std::strerror(err) << "): grant rtprio to this user\n";
    }
}

class AlsaStream final : public audio::AudioStream {
public:
    AlsaStream(const audio::StreamConfig& config, audio::AudioCallback& callback) : rate_(config.sampleRate) {
        PcmRequest request;
        request.sampleRate = config.sampleRate;
        request.periodFrames = config.bufferFrames;
        request.periods = kPeriods;
        request.channels = config.outputChannels;
        playback_ = std::make_unique<AlsaPcm>(config.device.uid, SND_PCM_STREAM_PLAYBACK, request);
        if (config.inputChannels > 0) {
            request.channels = config.inputChannels;
            request.periodFrames = playback_->format().periodFrames; // one clock, one period
            request.exactPeriod = true;
            capture_ = std::make_unique<AlsaPcm>(config.device.uid, SND_PCM_STREAM_CAPTURE, request);
        }
        duplex_ = std::make_unique<Duplex>(capture_.get(), capture_ ? capture_->format() : PcmFormat{}, *playback_,
                                           playback_->format(), callback);
    }
    ~AlsaStream() override { stop(); }

    void start() override {
        if (thread_.joinable()) return;
        if (const auto error = duplex_->start(); !error.empty()) throw std::runtime_error(error);
        running_ = true;
        try {
            thread_ = std::thread([this] {
                becomeRealtime();
                while (running_.load(std::memory_order_relaxed) && duplex_->runPeriod()) {
                }
            });
        } catch (...) {
            running_ = false;
            duplex_->stop();
            throw;
        }
    }
    // The thread sees running_ within a period, or within kWaitMs if the device clock stopped.
    void stop() noexcept override {
        running_ = false;
        if (thread_.joinable()) thread_.join();
        duplex_->stop();
    }
    std::uint32_t bufferFrames() const noexcept override { return playback_->format().periodFrames; }
    std::uint32_t maxFrames() const noexcept override { return playback_->format().periodFrames; }
    double sampleRate() const noexcept override { return rate_; }
    audio::StreamStatus status() override { return duplex_->status(); }

private:
    double rate_;
    std::unique_ptr<AlsaPcm> playback_;
    std::unique_ptr<AlsaPcm> capture_;
    std::unique_ptr<Duplex> duplex_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

class AlsaSystem final : public audio::AudioSystem {
public:
    std::string driver() const override { return kDriver; }
    std::string name() const override { return "ALSA"; }
    std::vector<audio::DeviceInfo> enumerateDevices() override { return alsa::enumerateDevices(); }
    // Two cards are two clocks: never joined (spec §2.2).
    bool canPairDevices() const noexcept override { return false; }
    std::unique_ptr<audio::DevicePair> pairDevices(const std::string&, const std::string&, double) override {
        throw std::runtime_error("ALSA devices are not joined: use one card for inputs and outputs");
    }
    std::unique_ptr<audio::AudioStream> openStream(const audio::StreamConfig& config,
                                                   audio::AudioCallback& callback) override {
        return std::make_unique<AlsaStream>(config, callback);
    }
};

} // namespace

std::unique_ptr<audio::AudioSystem> createSystem() { return std::make_unique<AlsaSystem>(); }

} // namespace hep::alsa
