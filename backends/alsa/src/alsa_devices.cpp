#include "alsa_devices.hpp"

#include "hep/alsa/alsa.hpp"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace hep::alsa {
namespace {

constexpr std::array<unsigned, 8> kCommonRates{32000, 44100, 48000, 88200, 96000, 176400, 192000, 384000};
constexpr snd_pcm_uframes_t kMaxListedPeriod = 8192;
constexpr std::uint32_t kPreferredPeriod = 64;

template <typename T, int (*Alloc)(T**), void (*Free)(T*)> std::unique_ptr<T, void (*)(T*)> make() {
    T* p = nullptr;
    if (Alloc(&p) < 0 || p == nullptr) throw std::bad_alloc();
    return {p, Free};
}

struct CtlCloser {
    void operator()(snd_ctl_t* c) const noexcept { snd_ctl_close(c); }
};
struct PcmCloser {
    void operator()(snd_pcm_t* p) const noexcept { snd_pcm_close(p); }
};

std::string text(const char* s) { return s != nullptr ? std::string(s) : std::string{}; }

struct Probe {
    bool exists = false; // the device has this direction (from the control interface)
    bool read = false;   // its limits were read (it was not busy)
    std::uint32_t channels = 0;
    std::vector<audio::SampleRateRange> rates;
    std::uint32_t minPeriod = 0;
    std::uint32_t maxPeriod = 0;
};

// The last limits read per device and direction: a device busy in our own
// stream (or another program) keeps what it had when it was free.
std::mutex cacheMutex;
std::map<std::string, Probe> cache;

Probe readLimits(const std::string& uid, snd_pcm_stream_t stream) {
    Probe out;
    out.exists = true;
    snd_pcm_t* raw = nullptr;
    if (snd_pcm_open(&raw, uid.c_str(), stream, SND_PCM_NONBLOCK) < 0) return out;
    const std::unique_ptr<snd_pcm_t, PcmCloser> pcm(raw);
    const auto hw = make<snd_pcm_hw_params_t, snd_pcm_hw_params_malloc, snd_pcm_hw_params_free>();
    if (snd_pcm_hw_params_any(pcm.get(), hw.get()) < 0) return out;
    unsigned maxChannels = 0;
    snd_pcm_hw_params_get_channels_max(hw.get(), &maxChannels);
    out.channels = maxChannels;
    for (unsigned rate : kCommonRates) {
        if (snd_pcm_hw_params_test_rate(pcm.get(), hw.get(), rate, 0) == 0) {
            out.rates.push_back({static_cast<double>(rate), static_cast<double>(rate)});
        }
    }
    snd_pcm_uframes_t lo = 0, hi = 0;
    int dir = 0;
    snd_pcm_hw_params_get_period_size_min(hw.get(), &lo, &dir);
    snd_pcm_hw_params_get_period_size_max(hw.get(), &hi, &dir);
    out.minPeriod = static_cast<std::uint32_t>(lo);
    out.maxPeriod = static_cast<std::uint32_t>(std::min(hi, kMaxListedPeriod));
    out.read = true;
    return out;
}

Probe probe(snd_ctl_t* ctl, int device, const std::string& uid, snd_pcm_stream_t stream) {
    const auto info = make<snd_pcm_info_t, snd_pcm_info_malloc, snd_pcm_info_free>();
    snd_pcm_info_set_device(info.get(), static_cast<unsigned>(device));
    snd_pcm_info_set_subdevice(info.get(), 0);
    snd_pcm_info_set_stream(info.get(), stream);
    if (snd_ctl_pcm_info(ctl, info.get()) < 0) return {}; // no such direction
    Probe p = readLimits(uid, stream);
    const std::string key = uid + (stream == SND_PCM_STREAM_CAPTURE ? "/c" : "/p");
    const std::lock_guard lock(cacheMutex);
    if (p.read) {
        cache[key] = p;
    } else if (const auto it = cache.find(key); it != cache.end()) {
        p = it->second;
    }
    return p;
}

// Rates both directions offer (a full-duplex device runs on one clock).
std::vector<audio::SampleRateRange> common(const Probe& a, const Probe& b) {
    if (a.channels == 0) return b.rates;
    if (b.channels == 0) return a.rates;
    std::vector<audio::SampleRateRange> both;
    for (const auto& r : a.rates) {
        if (std::any_of(b.rates.begin(), b.rates.end(), [&](const auto& s) { return s.minimum == r.minimum; })) {
            both.push_back(r);
        }
    }
    return both;
}

std::string pcmName(snd_ctl_t* ctl, int device) {
    const auto info = make<snd_pcm_info_t, snd_pcm_info_malloc, snd_pcm_info_free>();
    snd_pcm_info_set_device(info.get(), static_cast<unsigned>(device));
    for (const auto stream : {SND_PCM_STREAM_PLAYBACK, SND_PCM_STREAM_CAPTURE}) {
        snd_pcm_info_set_stream(info.get(), stream);
        if (snd_ctl_pcm_info(ctl, info.get()) >= 0) return text(snd_pcm_info_get_name(info.get()));
    }
    return {};
}

audio::DeviceInfo describe(int device, snd_ctl_t* ctl, snd_ctl_card_info_t* card) {
    audio::DeviceInfo d;
    d.uid = "hw:CARD=" + text(snd_ctl_card_info_get_id(card)) + ",DEV=" + std::to_string(device);
    d.driver = kDriver;
    d.manufacturer = text(snd_ctl_card_info_get_driver(card));
    d.transport = d.manufacturer.find("USB") != std::string::npos ? "USB" : "Built-in"; // I2S HATs, on-board codecs
    d.name = text(snd_ctl_card_info_get_name(card));
    if (const std::string pcm = pcmName(ctl, device); device > 0 && !pcm.empty()) d.name += " · " + pcm;

    const Probe in = probe(ctl, device, d.uid, SND_PCM_STREAM_CAPTURE);
    const Probe out = probe(ctl, device, d.uid, SND_PCM_STREAM_PLAYBACK);
    d.inputChannels = in.channels;
    d.outputChannels = out.channels;
    d.sampleRates = common(in, out);
    d.minBufferFrames = std::max(in.minPeriod, out.minPeriod);
    d.maxBufferFrames = in.channels == 0 ? out.maxPeriod
                        : out.channels == 0 ? in.maxPeriod
                                            : std::min(in.maxPeriod, out.maxPeriod);
    d.currentBufferFrames = std::clamp(kPreferredPeriod, d.minBufferFrames, std::max(d.minBufferFrames, d.maxBufferFrames));
    d.currentSampleRate = 0.0; // a hw: device has no rate until it is opened
    return d;
}

void listCard(int card, std::vector<audio::DeviceInfo>& devices) {
    snd_ctl_t* raw = nullptr;
    if (snd_ctl_open(&raw, ("hw:" + std::to_string(card)).c_str(), 0) < 0) return;
    const std::unique_ptr<snd_ctl_t, CtlCloser> ctl(raw);
    const auto info = make<snd_ctl_card_info_t, snd_ctl_card_info_malloc, snd_ctl_card_info_free>();
    if (snd_ctl_card_info(ctl.get(), info.get()) < 0) return;
    int device = -1;
    while (snd_ctl_pcm_next_device(ctl.get(), &device) == 0 && device >= 0) {
        auto d = describe(device, ctl.get(), info.get());
        if (d.inputChannels > 0 || d.outputChannels > 0) devices.push_back(std::move(d));
    }
}

} // namespace

std::vector<audio::DeviceInfo> enumerateDevices() {
    std::vector<audio::DeviceInfo> devices;
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0) listCard(card, devices);
    // ALSA has no system default for hw: devices: the first one with each direction
    // (on a Pi 5, card 0 is often HDMI, playback only).
    const auto firstIn = std::find_if(devices.begin(), devices.end(), [](const auto& d) { return d.inputChannels > 0; });
    const auto firstOut = std::find_if(devices.begin(), devices.end(), [](const auto& d) { return d.outputChannels > 0; });
    if (firstIn != devices.end()) firstIn->isDefaultInput = true;
    if (firstOut != devices.end()) firstOut->isDefaultOutput = true;
    return devices;
}

} // namespace hep::alsa
