#include "ca_util.hpp"
#include "hep/coreaudio/coreaudio.hpp"

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace hep::coreaudio {
namespace {

constexpr auto kSettleTimeout = std::chrono::seconds(2);
constexpr auto kPollInterval = std::chrono::milliseconds(20);

// Owns one Core Foundation reference.
template <typename T>
class CfRef {
public:
    explicit CfRef(T ref) : ref_(ref) {}
    ~CfRef() {
        if (ref_ != nullptr) CFRelease(ref_);
    }
    CfRef(const CfRef&) = delete;
    CfRef& operator=(const CfRef&) = delete;
    CfRef(CfRef&& other) noexcept : ref_(other.ref_) { other.ref_ = nullptr; }
    CfRef& operator=(CfRef&&) = delete;
    T get() const noexcept { return ref_; }

private:
    T ref_;
};

CfRef<CFStringRef> cfString(const std::string& s) {
    return CfRef<CFStringRef>(CFStringCreateWithCString(kCFAllocatorDefault, s.c_str(), kCFStringEncodingUTF8));
}

CfRef<CFMutableDictionaryRef> cfDictionary() {
    return CfRef<CFMutableDictionaryRef>(CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                   &kCFTypeDictionaryValueCallBacks));
}

template <typename Ready>
bool waitFor(Ready ready) {
    const auto deadline = std::chrono::steady_clock::now() + kSettleTimeout;
    while (!ready()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(kPollInterval);
    }
    return true;
}

AudioDeviceID require(const std::string& uid, const char* role) {
    const auto id = detail::findDevice(uid);
    if (!id) throw std::runtime_error(std::string(role) + " device '" + uid + "' not found");
    return *id;
}

std::string uniqueUid() {
    static std::atomic<unsigned> counter{0};
    return "com.hephaestus.pair." + std::to_string(getpid()) + "." + std::to_string(counter.fetch_add(1));
}

// {uid, drift?} as an aggregate sub-device description.
CfRef<CFMutableDictionaryRef> subDevice(const std::string& uid, bool driftCompensated) {
    auto d = cfDictionary();
    const auto cfUid = cfString(uid);
    CFDictionarySetValue(d.get(), CFSTR(kAudioSubDeviceUIDKey), cfUid.get());
    if (driftCompensated) {
        const int one = 1;
        const CfRef<CFNumberRef> on(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &one));
        CFDictionarySetValue(d.get(), CFSTR(kAudioSubDeviceDriftCompensationKey), on.get());
    }
    return d;
}

CfRef<CFMutableDictionaryRef> aggregateDescription(const std::string& uid, const std::string& name,
                                                   const std::string& inputUid, const std::string& outputUid) {
    auto desc = cfDictionary();
    const auto cfUid = cfString(uid);
    const auto cfName = cfString(name);
    const auto cfMain = cfString(outputUid);
    const int one = 1;
    const CfRef<CFNumberRef> isPrivate(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &one));
    CFDictionarySetValue(desc.get(), CFSTR(kAudioAggregateDeviceUIDKey), cfUid.get());
    CFDictionarySetValue(desc.get(), CFSTR(kAudioAggregateDeviceNameKey), cfName.get());
    CFDictionarySetValue(desc.get(), CFSTR(kAudioAggregateDeviceIsPrivateKey), isPrivate.get());
    CFDictionarySetValue(desc.get(), CFSTR(kAudioAggregateDeviceMainSubDeviceKey), cfMain.get());
    const CfRef<CFMutableArrayRef> subs(CFArrayCreateMutable(kCFAllocatorDefault, 2, &kCFTypeArrayCallBacks));
    const auto in = subDevice(inputUid, true); // the output device is the clock
    const auto out = subDevice(outputUid, false);
    CFArrayAppendValue(subs.get(), in.get());
    CFArrayAppendValue(subs.get(), out.get());
    CFDictionarySetValue(desc.get(), CFSTR(kAudioAggregateDeviceSubDeviceListKey), subs.get());
    return desc;
}

} // namespace

PairedDevice::PairedDevice(const std::string& inputUid, const std::string& outputUid, double sampleRate)
    : inputUid_(inputUid), outputUid_(outputUid) {
    const AudioDeviceID input = require(inputUid, "input");
    const AudioDeviceID output = require(outputUid, "output");
    for (AudioDeviceID dev : {input, output}) {
        const double previous = detail::nominalSampleRate(dev);
        if (std::fabs(previous - sampleRate) < 0.5) continue;
        restore_.push_back({dev, previous, sampleRate}); // before setting: restored even if the wait times out
        if (!detail::setProperty(dev, kAudioDevicePropertyNominalSampleRate, Float64{sampleRate}) ||
            !waitFor([&] { return std::fabs(detail::nominalSampleRate(dev) - sampleRate) < 0.5; })) {
            const std::string name = detail::stringProperty(dev, kAudioObjectPropertyName);
            destroy();
            throw std::runtime_error("cannot set " + name + " to " + std::to_string(static_cast<long>(sampleRate)) + " Hz");
        }
    }
    outputOffset_ = detail::channelCount(input, kAudioObjectPropertyScopeOutput);
    const std::uint32_t wantIn = detail::channelCount(input, kAudioObjectPropertyScopeInput);
    const std::uint32_t wantOut = outputOffset_ + detail::channelCount(output, kAudioObjectPropertyScopeOutput);

    const std::string uid = uniqueUid();
    const std::string name = "Hephaestus: " + detail::stringProperty(input, kAudioObjectPropertyName) + " \u2192 " +
                             detail::stringProperty(output, kAudioObjectPropertyName);
    const auto desc = aggregateDescription(uid, name, inputUid, outputUid);
    AudioObjectID created = kAudioObjectUnknown;
    if (const OSStatus s = AudioHardwareCreateAggregateDevice(desc.get(), &created); s != noErr) {
        destroy();
        throw std::runtime_error("cannot pair the devices (OSStatus " + std::to_string(s) + ")");
    }
    id_ = created;
    const bool ready = waitFor([&] {
        return detail::findDevice(uid).has_value() &&
               detail::channelCount(created, kAudioObjectPropertyScopeInput) >= wantIn &&
               detail::channelCount(created, kAudioObjectPropertyScopeOutput) >= wantOut;
    });
    if (!ready) {
        destroy();
        throw std::runtime_error("the paired device did not come up");
    }
}

PairedDevice::~PairedDevice() { destroy(); }

void PairedDevice::destroy() noexcept {
    if (id_ != kAudioObjectUnknown) {
        AudioHardwareDestroyAggregateDevice(id_);
        id_ = kAudioObjectUnknown;
    }
    // Only devices still at the rate we set: someone may have chosen another since.
    for (const Restore& r : restore_) {
        if (std::fabs(detail::nominalSampleRate(r.device) - r.set) >= 0.5) continue;
        if (detail::setProperty(r.device, kAudioDevicePropertyNominalSampleRate, Float64{r.rate})) {
            waitFor([&] { return std::fabs(detail::nominalSampleRate(r.device) - r.rate) < 0.5; }); // reopen sees it
        }
    }
    restore_.clear();
}

audio::DeviceInfo PairedDevice::info() const { return detail::describeDevice(id_); }

} // namespace hep::coreaudio
