#include "alsa_pcm.hpp"

#include <array>
#include <cerrno>
#include <cmath>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace hep::alsa {
namespace {

// Best first: the 8x8 HATs and most interfaces run 32-bit slots.
constexpr std::array<std::pair<snd_pcm_format_t, audio::SampleFormat>, 5> kFormats{{
    {SND_PCM_FORMAT_S32_LE, audio::SampleFormat::Int32},
    {SND_PCM_FORMAT_S24_3LE, audio::SampleFormat::Int24},
    {SND_PCM_FORMAT_S24_LE, audio::SampleFormat::Int24In32},
    {SND_PCM_FORMAT_FLOAT_LE, audio::SampleFormat::Float32},
    {SND_PCM_FORMAT_S16_LE, audio::SampleFormat::Int16},
}};

void check(int err, const std::string& what) {
    if (err < 0) throw std::runtime_error(what + ": " + snd_strerror(err));
}

struct HwParams {
    snd_pcm_hw_params_t* p = nullptr;
    HwParams() {
        if (snd_pcm_hw_params_malloc(&p) < 0) throw std::bad_alloc();
    }
    ~HwParams() { snd_pcm_hw_params_free(p); }
    HwParams(const HwParams&) = delete;
    HwParams& operator=(const HwParams&) = delete;
};

struct SwParams {
    snd_pcm_sw_params_t* p = nullptr;
    SwParams() {
        if (snd_pcm_sw_params_malloc(&p) < 0) throw std::bad_alloc();
    }
    ~SwParams() { snd_pcm_sw_params_free(p); }
    SwParams(const SwParams&) = delete;
    SwParams& operator=(const SwParams&) = delete;
};

} // namespace

AlsaPcm::AlsaPcm(const std::string& device, snd_pcm_stream_t stream, const PcmRequest& request)
    : device_(device), capture_(stream == SND_PCM_STREAM_CAPTURE) {
    check(snd_pcm_open(&pcm_, device.c_str(), stream, 0), "cannot open " + device);
    try {
        negotiate(request);
    } catch (...) {
        snd_pcm_close(pcm_);
        pcm_ = nullptr;
        throw;
    }
}

AlsaPcm::~AlsaPcm() {
    if (pcm_ != nullptr) {
        snd_pcm_drop(pcm_);
        snd_pcm_close(pcm_);
    }
}

void AlsaPcm::negotiate(const PcmRequest& request) {
    const std::string side = device_ + (capture_ ? " (capture)" : " (playback)");
    HwParams hw;
    check(snd_pcm_hw_params_any(pcm_, hw.p), side);
    check(snd_pcm_hw_params_set_rate_resample(pcm_, hw.p, 0), side + ": resampling");
    check(snd_pcm_hw_params_set_access(pcm_, hw.p, SND_PCM_ACCESS_RW_INTERLEAVED), side + ": interleaved access");
    // The first format the card has at all: hw: devices offer their formats at
    // every rate they support, so a later refusal of the rate is the rate's.
    bool found = false;
    for (const auto& [alsaFormat, format] : kFormats) {
        if (snd_pcm_hw_params_test_format(pcm_, hw.p, alsaFormat) == 0) {
            check(snd_pcm_hw_params_set_format(pcm_, hw.p, alsaFormat), side + ": format");
            format_.format = format;
            found = true;
            break;
        }
    }
    if (!found) throw std::runtime_error(side + ": no supported sample format (S32, S24, float, S16)");
    check(snd_pcm_hw_params_set_channels(pcm_, hw.p, request.channels),
          side + ": " + std::to_string(request.channels) + " channels");
    const auto rate = static_cast<unsigned>(std::lround(request.sampleRate));
    check(snd_pcm_hw_params_set_rate(pcm_, hw.p, rate, 0), side + ": " + std::to_string(rate) + " Hz");

    snd_pcm_uframes_t period = request.periodFrames;
    if (request.exactPeriod) {
        check(snd_pcm_hw_params_set_period_size(pcm_, hw.p, period, 0),
              side + ": a period of " + std::to_string(period) + " frames");
    } else {
        int dir = 0;
        check(snd_pcm_hw_params_set_period_size_near(pcm_, hw.p, &period, &dir), side + ": period size");
    }
    unsigned periods = request.periods;
    int dir = 0;
    check(snd_pcm_hw_params_set_periods_near(pcm_, hw.p, &periods, &dir), side + ": periods");
    check(snd_pcm_hw_params(pcm_, hw.p), side + ": hardware parameters");
    check(snd_pcm_hw_params_get_period_size(hw.p, &period, &dir), side);
    if (dir != 0) throw std::runtime_error(side + ": the card offers no whole period near " + std::to_string(request.periodFrames));
    snd_pcm_uframes_t buffer = 0;
    check(snd_pcm_hw_params_get_buffer_size(hw.p, &buffer), side);
    periods = static_cast<unsigned>(buffer / period); // what really fits: the silence queued at start must
    if (periods < 2) throw std::runtime_error(side + ": the buffer holds less than two periods");

    // Started by hand (linked streams start together), woken once per period.
    SwParams sw;
    snd_pcm_uframes_t boundary = 0;
    check(snd_pcm_sw_params_current(pcm_, sw.p), side);
    check(snd_pcm_sw_params_get_boundary(sw.p, &boundary), side);
    check(snd_pcm_sw_params_set_start_threshold(pcm_, sw.p, boundary), side + ": start threshold");
    check(snd_pcm_sw_params_set_avail_min(pcm_, sw.p, period), side + ": avail min");
    check(snd_pcm_sw_params(pcm_, sw.p), side + ": software parameters");

    format_.channels = request.channels;
    format_.periodFrames = static_cast<std::uint32_t>(period);
    format_.periods = periods;
}

namespace {

// 0 when the device is ready, -ETIMEDOUT when its clock stopped, or its error.
long waitFor(snd_pcm_t* pcm) noexcept {
    const int r = snd_pcm_wait(pcm, kWaitMs);
    if (r > 0) return 0;
    return r == 0 ? -ETIMEDOUT : r;
}

} // namespace

long AlsaPcm::read(void* interleaved, std::uint32_t frames) noexcept {
    if (const long w = waitFor(pcm_); w < 0) return w;
    return static_cast<long>(snd_pcm_readi(pcm_, interleaved, frames));
}

long AlsaPcm::write(const void* interleaved, std::uint32_t frames) noexcept {
    if (const long w = waitFor(pcm_); w < 0) return w;
    return static_cast<long>(snd_pcm_writei(pcm_, interleaved, frames));
}

int AlsaPcm::prepare() noexcept { return snd_pcm_prepare(pcm_); }
int AlsaPcm::start() noexcept { return snd_pcm_start(pcm_); }
int AlsaPcm::drop() noexcept { return snd_pcm_drop(pcm_); }
int AlsaPcm::unlink() noexcept { return snd_pcm_unlink(pcm_); }
int AlsaPcm::resume() noexcept { return snd_pcm_resume(pcm_); }

int AlsaPcm::link(Pcm& other) noexcept {
    auto* alsa = dynamic_cast<AlsaPcm*>(&other);
    return alsa != nullptr ? snd_pcm_link(pcm_, alsa->pcm_) : -EINVAL;
}

} // namespace hep::alsa
