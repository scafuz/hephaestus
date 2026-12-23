#include "ca_util.hpp"
#include "hep/coreaudio/coreaudio.hpp"

#include <Block.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace hep::coreaudio {
namespace {

constexpr auto kRateSettleTimeout = std::chrono::seconds(2);
constexpr auto kRatePollInterval = std::chrono::milliseconds(20);
// A device that just appeared (a freshly made aggregate) may refuse to start
// for a moment: retry briefly before giving up.
constexpr int kStartAttempts = 10;
constexpr auto kStartRetryInterval = std::chrono::milliseconds(50);

std::string osStatusText(OSStatus s) { return "OSStatus " + std::to_string(s); }

void requireFloat32Streams(AudioDeviceID device, AudioObjectPropertyScope scope, const char* label) {
    for (AudioStreamID stream : detail::getArray<AudioStreamID>(device, kAudioDevicePropertyStreams, scope)) {
        AudioStreamBasicDescription fmt{};
        if (!detail::getProperty(stream, kAudioStreamPropertyVirtualFormat, kAudioObjectPropertyScopeGlobal, fmt)) {
            throw std::runtime_error(std::string("cannot read ") + label + " stream format");
        }
        const bool isFloat32 = fmt.mFormatID == kAudioFormatLinearPCM && (fmt.mFormatFlags & kAudioFormatFlagIsFloat) &&
                               fmt.mBitsPerChannel == 32;
        if (!isFloat32) {
            throw std::runtime_error(std::string(label) + " stream is not 32-bit float at the HAL: unsupported");
        }
    }
}

const AudioObjectPropertyAddress kListened[] = {
    {kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
    {kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
    {kAudioDeviceProcessorOverload, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
};

void atomicMax(std::atomic<std::uint64_t>& target, std::uint64_t value) noexcept {
    std::uint64_t prev = target.load(std::memory_order_relaxed);
    while (value > prev && !target.compare_exchange_weak(prev, value, std::memory_order_relaxed)) {
    }
}

} // namespace

struct HalStream::Impl {
    Impl(const audio::StreamConfig& cfg, audio::AudioCallback& cb) : config(cfg), callback(cb) {}

    audio::StreamConfig config;
    audio::AudioCallback& callback;
    AudioDeviceID device = kAudioObjectUnknown;
    AudioDeviceIOProcID procId = nullptr;
    bool running = false;
    // Property listeners run on our own serial queue so close() can fence them:
    // after removal, dispatch_sync guarantees no callback still uses `this`.
    dispatch_queue_t listenerQueue = nullptr;
    AudioObjectPropertyListenerBlock listenerBlock = nullptr;
    std::size_t listenersAdded = 0;

    double previousRate = 0.0;
    UInt32 previousBuffer = 0;
    std::uint32_t acceptedBuffer = 0;
    std::uint32_t maxFrames = 0;
    double ticksToUs = 0.0;

    std::vector<std::vector<float>> inBuf;
    std::vector<std::vector<float>> outBuf;
    std::vector<const float*> inPtrs;
    std::vector<float*> outPtrs;

    std::atomic<std::uint64_t> callbacks{0};
    std::atomic<std::uint64_t> overloads{0};
    std::atomic<std::uint64_t> oversized{0};
    std::atomic<std::uint64_t> maxTicks{0};
    std::atomic<bool> alive{true};
    std::atomic<bool> rateChanged{false};

    void open();
    void configureRate();
    void configureBuffer();
    void allocate();
    void close() noexcept;

    void deinterleave(const AudioBufferList* in, std::uint32_t frames) noexcept;
    void interleave(AudioBufferList* out, std::uint32_t frames) noexcept;

    static OSStatus ioProc(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* inData, const AudioTimeStamp*,
                           AudioBufferList* outData, const AudioTimeStamp*, void* client);
    void onPropertiesChanged(UInt32 count, const AudioObjectPropertyAddress* addresses) noexcept;
    void addListeners();
    void removeListeners() noexcept;
    void restoreSettings() noexcept;
};

void HalStream::Impl::configureRate() {
    previousRate = detail::nominalSampleRate(device);
    if (std::fabs(previousRate - config.sampleRate) < 0.5) return;
    const Float64 wanted = config.sampleRate;
    if (!detail::setProperty(device, kAudioDevicePropertyNominalSampleRate, wanted)) {
        throw std::runtime_error("device refused sample rate " + std::to_string(config.sampleRate));
    }
    // The HAL applies rate changes asynchronously: wait for the read-back.
    const auto deadline = std::chrono::steady_clock::now() + kRateSettleTimeout;
    while (std::fabs(detail::nominalSampleRate(device) - config.sampleRate) >= 0.5) {
        if (std::chrono::steady_clock::now() > deadline) {
            throw std::runtime_error("device did not switch to " + std::to_string(config.sampleRate) + " Hz");
        }
        std::this_thread::sleep_for(kRatePollInterval);
    }
}

void HalStream::Impl::configureBuffer() {
    detail::getProperty(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, previousBuffer);
    const UInt32 wanted = config.bufferFrames;
    if (previousBuffer != wanted) {
        // Some fixed-buffer devices reject the set: the read-back below decides.
        detail::setProperty(device, kAudioDevicePropertyBufferFrameSize, wanted);
    }
    UInt32 actual = 0;
    detail::getProperty(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, actual);
    if (actual == 0) throw std::runtime_error("cannot read back the buffer size");
    acceptedBuffer = actual;
}

void HalStream::Impl::allocate() {
    AudioValueRange range{};
    detail::getProperty(device, kAudioDevicePropertyBufferFrameSizeRange, kAudioObjectPropertyScopeGlobal, range);
    maxFrames = std::max<std::uint32_t>(acceptedBuffer, static_cast<std::uint32_t>(range.mMaximum));
    inBuf.assign(config.inputChannels, std::vector<float>(maxFrames, 0.0f));
    outBuf.assign(config.outputChannels, std::vector<float>(maxFrames, 0.0f));
    inPtrs.clear();
    outPtrs.clear();
    for (auto& c : inBuf) inPtrs.push_back(c.data());
    for (auto& c : outBuf) outPtrs.push_back(c.data());
    mach_timebase_info_data_t tb{};
    mach_timebase_info(&tb);
    ticksToUs = static_cast<double>(tb.numer) / static_cast<double>(tb.denom) / 1000.0;
}

void HalStream::Impl::open() {
    const auto found = detail::findDevice(config.device.uid);
    if (!found) throw std::runtime_error("device '" + config.device.name + "' is no longer available");
    device = *found;

    configureRate();
    configureBuffer();
    // inputChannels == 0: output-only use, the device inputs (if any) are ignored.
    const bool useInputs = config.inputChannels > 0;
    if (useInputs) requireFloat32Streams(device, kAudioObjectPropertyScopeInput, "input");
    requireFloat32Streams(device, kAudioObjectPropertyScopeOutput, "output");
    if ((useInputs && detail::channelCount(device, kAudioObjectPropertyScopeInput) != config.inputChannels) ||
        detail::channelCount(device, kAudioObjectPropertyScopeOutput) != config.outputChannels) {
        throw std::runtime_error("device channel layout changed since enumeration");
    }
    allocate();

    if (const OSStatus s = AudioDeviceCreateIOProcID(device, &Impl::ioProc, this, &procId); s != noErr) {
        throw std::runtime_error("AudioDeviceCreateIOProcID failed: " + osStatusText(s));
    }
    addListeners(); // only after configuration, so our own changes are not reported
}

void HalStream::Impl::addListeners() {
    listenerQueue = dispatch_queue_create("hep.coreaudio.listener", DISPATCH_QUEUE_SERIAL);
    Impl* self = this;
    listenerBlock = Block_copy(^(UInt32 count, const AudioObjectPropertyAddress* addresses) {
      self->onPropertiesChanged(count, addresses);
    });
    for (const auto& addr : kListened) {
        if (const OSStatus s = AudioObjectAddPropertyListenerBlock(device, &addr, listenerQueue, listenerBlock);
            s != noErr) {
            throw std::runtime_error("cannot watch device state: " + osStatusText(s));
        }
        ++listenersAdded;
    }
}

void HalStream::Impl::removeListeners() noexcept {
    for (std::size_t i = 0; i < listenersAdded; ++i) {
        AudioObjectRemovePropertyListenerBlock(device, &kListened[i], listenerQueue, listenerBlock);
    }
    listenersAdded = 0;
    if (listenerQueue != nullptr) {
        dispatch_sync(listenerQueue, ^{}); // fence: any in-flight callback has returned
        dispatch_release(listenerQueue);
        listenerQueue = nullptr;
    }
    if (listenerBlock != nullptr) {
        Block_release(listenerBlock);
        listenerBlock = nullptr;
    }
}

// Restores only what still holds the value we set: another client may have
// changed the device meanwhile, and its choice wins.
void HalStream::Impl::restoreSettings() noexcept {
    if (device == kAudioObjectUnknown || !alive.load()) return;
    UInt32 current = 0;
    if (previousBuffer != 0 && previousBuffer != acceptedBuffer &&
        detail::getProperty(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, current) &&
        current == acceptedBuffer) {
        detail::setProperty(device, kAudioDevicePropertyBufferFrameSize, previousBuffer);
    }
    if (previousRate > 0.0 && std::fabs(previousRate - config.sampleRate) >= 0.5 && !rateChanged.load() &&
        std::fabs(detail::nominalSampleRate(device) - config.sampleRate) < 0.5) {
        const Float64 rate = previousRate;
        detail::setProperty(device, kAudioDevicePropertyNominalSampleRate, rate);
    }
}

void HalStream::Impl::close() noexcept {
    if (running) {
        AudioDeviceStop(device, procId);
        running = false;
    }
    removeListeners();
    if (procId != nullptr) {
        AudioDeviceDestroyIOProcID(device, procId);
        procId = nullptr;
    }
    restoreSettings();
}

void HalStream::Impl::deinterleave(const AudioBufferList* in, std::uint32_t frames) noexcept {
    std::uint32_t channel = 0;
    if (in != nullptr) {
        for (UInt32 b = 0; b < in->mNumberBuffers; ++b) {
            const AudioBuffer& buf = in->mBuffers[b];
            const auto* src = static_cast<const float*>(buf.mData);
            const UInt32 n = buf.mNumberChannels;
            // Never read past this buffer, whatever the other buffers hold.
            const std::uint32_t avail =
                n == 0 ? 0 : std::min<std::uint32_t>(frames, buf.mDataByteSize / (n * sizeof(float)));
            for (UInt32 c = 0; c < n && channel < inBuf.size(); ++c, ++channel) {
                float* dst = inBuf[channel].data();
                const std::uint32_t valid = src == nullptr ? 0 : avail;
                for (std::uint32_t i = 0; i < valid; ++i) dst[i] = src[i * n + c];
                std::memset(dst + valid, 0, sizeof(float) * (frames - valid));
            }
        }
    }
    for (; channel < inBuf.size(); ++channel) std::memset(inBuf[channel].data(), 0, sizeof(float) * frames);
}

void HalStream::Impl::interleave(AudioBufferList* out, std::uint32_t frames) noexcept {
    std::uint32_t channel = 0;
    for (UInt32 b = 0; b < out->mNumberBuffers; ++b) {
        AudioBuffer& buf = out->mBuffers[b];
        auto* dst = static_cast<float*>(buf.mData);
        const UInt32 n = buf.mNumberChannels;
        if (dst == nullptr || n == 0) {
            channel += n;
            continue;
        }
        // frames is the minimum over all output buffers; clear any surplus.
        const std::uint32_t capacity = buf.mDataByteSize / (n * sizeof(float));
        for (UInt32 c = 0; c < n; ++c, ++channel) {
            const float* src = channel < outBuf.size() ? outBuf[channel].data() : nullptr;
            for (std::uint32_t i = 0; i < frames; ++i) dst[i * n + c] = src != nullptr ? src[i] : 0.0f;
        }
        if (capacity > frames) std::memset(dst + frames * n, 0, sizeof(float) * (capacity - frames) * n);
    }
}

OSStatus HalStream::Impl::ioProc(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* inData,
                                 const AudioTimeStamp*, AudioBufferList* outData, const AudioTimeStamp*, void* client) {
    auto* self = static_cast<Impl*>(client);
    if (outData == nullptr || outData->mNumberBuffers == 0 || outData->mBuffers[0].mNumberChannels == 0) {
        return noErr;
    }
    std::uint32_t frames = UINT32_MAX;
    for (UInt32 b = 0; b < outData->mNumberBuffers; ++b) {
        const AudioBuffer& buf = outData->mBuffers[b];
        if (buf.mData != nullptr && buf.mNumberChannels != 0) {
            frames = std::min<std::uint32_t>(frames, buf.mDataByteSize / (buf.mNumberChannels * sizeof(float)));
        }
    }
    if (frames == 0 || frames == UINT32_MAX) return noErr;
    if (frames > self->maxFrames) {
        for (UInt32 b = 0; b < outData->mNumberBuffers; ++b) {
            if (outData->mBuffers[b].mData != nullptr) {
                std::memset(outData->mBuffers[b].mData, 0, outData->mBuffers[b].mDataByteSize);
            }
        }
        self->oversized.fetch_add(1, std::memory_order_relaxed);
        return noErr;
    }

    const std::uint64_t t0 = mach_absolute_time();
    self->deinterleave(inData, frames);
    self->callback.process(self->inPtrs.data(), static_cast<std::uint32_t>(self->inPtrs.size()),
                           self->outPtrs.data(), static_cast<std::uint32_t>(self->outPtrs.size()), frames);
    self->interleave(outData, frames);
    atomicMax(self->maxTicks, mach_absolute_time() - t0);
    self->callbacks.fetch_add(1, std::memory_order_relaxed);
    return noErr;
}

void HalStream::Impl::onPropertiesChanged(UInt32 count, const AudioObjectPropertyAddress* addresses) noexcept {
    for (UInt32 i = 0; i < count; ++i) {
        switch (addresses[i].mSelector) {
        case kAudioDevicePropertyDeviceIsAlive: {
            UInt32 isAlive = 0; // a failed read on an unplugged device means dead
            detail::getProperty(device, kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, isAlive);
            if (isAlive == 0) alive.store(false);
            break;
        }
        case kAudioDevicePropertyNominalSampleRate:
            if (std::fabs(detail::nominalSampleRate(device) - config.sampleRate) >= 0.5) rateChanged.store(true);
            break;
        case kAudioDeviceProcessorOverload: overloads.fetch_add(1, std::memory_order_relaxed); break;
        default: break;
        }
    }
}

HalStream::HalStream(const audio::StreamConfig& config, audio::AudioCallback& callback)
    : impl_(std::make_unique<Impl>(config, callback)) {
    try {
        impl_->open();
    } catch (...) {
        impl_->close();
        throw;
    }
}

HalStream::~HalStream() { impl_->close(); }

void HalStream::start() {
    if (impl_->running) return;
    OSStatus s = noErr;
    for (int attempt = 0; attempt < kStartAttempts; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(kStartRetryInterval);
        s = AudioDeviceStart(impl_->device, impl_->procId);
        if (s == noErr) {
            impl_->running = true;
            return;
        }
    }
    throw std::runtime_error("AudioDeviceStart failed: " + osStatusText(s));
}

void HalStream::stop() noexcept {
    if (!impl_->running) return;
    AudioDeviceStop(impl_->device, impl_->procId);
    impl_->running = false;
}

std::uint32_t HalStream::bufferFrames() const noexcept { return impl_->acceptedBuffer; }
std::uint32_t HalStream::maxFrames() const noexcept { return impl_->maxFrames; }
double HalStream::sampleRate() const noexcept { return impl_->config.sampleRate; }

StreamStatus HalStream::status() {
    StreamStatus s;
    s.callbacks = impl_->callbacks.load(std::memory_order_relaxed);
    s.overloads = impl_->overloads.load(std::memory_order_relaxed);
    s.oversizedBuffers = impl_->oversized.load(std::memory_order_relaxed);
    s.maxCallbackUs = static_cast<double>(impl_->maxTicks.exchange(0, std::memory_order_relaxed)) * impl_->ticksToUs;
    s.deviceAlive = impl_->alive.load();
    s.sampleRateChanged = impl_->rateChanged.load();
    return s;
}

} // namespace hep::coreaudio
