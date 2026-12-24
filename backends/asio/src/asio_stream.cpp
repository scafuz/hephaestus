// An ASIO stream: every input and output channel of the driver, its double
// buffers converted to and from the engine's planar float.

#include "asio_stream.hpp"

#include "asio_driver.hpp"
#include "asio_logic.hpp"
#include "asio_sdk.hpp"
#include "host_thread.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace hep::asio::detail {

struct AsioStream::Impl {
    Impl(const audio::StreamConfig& cfg, audio::AudioCallback& cb) : config(cfg), callback(cb) {}

    void open();  // host thread
    void close() noexcept; // host thread
    void process(ASIOInt32 index) noexcept; // driver's audio thread

    audio::StreamConfig config;
    audio::AudioCallback& callback;
    std::string driverName;
    double previousRate = 0.0;
    std::uint32_t frames = 0;
    bool buffersCreated = false;
    bool running = false;
    bool outputReady = false; // the driver wants ASIOOutputReady() after each buffer

    std::vector<ASIOBufferInfo> buffers; // inputs first, then outputs
    std::vector<audio::SampleFormat> formats;
    std::vector<std::vector<float>> inBuf;
    std::vector<std::vector<float>> outBuf;
    std::vector<const float*> inPtrs;
    std::vector<float*> outPtrs;

    std::atomic<std::uint64_t> callbacks{0};
    std::atomic<std::uint64_t> overloads{0};
    std::atomic<std::uint64_t> maxCallbackNs{0};
    std::atomic<bool> resetRequested{false}; // rate change or driver reset: the host reopens
};

namespace {

// The driver's callbacks carry no user pointer: one stream at a time, as ASIO allows.
std::atomic<AsioStream::Impl*> g_active{nullptr};

void atomicMax(std::atomic<std::uint64_t>& target, std::uint64_t value) noexcept {
    std::uint64_t prev = target.load(std::memory_order_relaxed);
    while (value > prev && !target.compare_exchange_weak(prev, value, std::memory_order_relaxed)) {
    }
}

ASIOTime* onBufferSwitchTimeInfo(ASIOTime* params, ASIOInt32 index, ASIOBool) {
    if (auto* s = g_active.load(std::memory_order_acquire)) s->process(index);
    return params;
}

void onBufferSwitch(ASIOInt32 index, ASIOBool direct) { onBufferSwitchTimeInfo(nullptr, index, direct); }

void onSampleRateChanged(ASIOSampleRate) {
    if (auto* s = g_active.load(std::memory_order_acquire)) s->resetRequested.store(true);
}

ASIOInt32 onMessage(ASIOInt32 selector, ASIOInt32 value, void*, double*) {
    auto* s = g_active.load(std::memory_order_acquire);
    switch (selector) {
    case kAsioSelectorSupported:
        return value == kAsioResetRequest || value == kAsioEngineVersion || value == kAsioResyncRequest ||
                       value == kAsioLatenciesChanged || value == kAsioSupportsTimeInfo || value == kAsioOverload
                   ? 1
                   : 0;
    case kAsioEngineVersion: return 2;
    case kAsioResetRequest: // e.g. the buffer size changed in the driver's control panel
        if (s != nullptr) s->resetRequested.store(true);
        return 1;
    case kAsioResyncRequest:
    case kAsioOverload:
        if (s != nullptr) s->overloads.fetch_add(1, std::memory_order_relaxed);
        return 1;
    case kAsioLatenciesChanged: return 1;
    case kAsioSupportsTimeInfo: return 1;
    default: return 0;
    }
}

ASIOCallbacks g_callbacks{onBufferSwitch, onSampleRateChanged, onMessage, onBufferSwitchTimeInfo};

std::string rateText(double rate) { return std::to_string(std::lround(rate)) + " Hz"; }

} // namespace

void AsioStream::Impl::open() {
    if (g_active.load() != nullptr) throw std::runtime_error("ASIO: another stream is already open");
    const auto name = driverNameOf(config.device.uid);
    if (!name) throw std::runtime_error("not an ASIO device: " + config.device.uid);
    driverName = *name;
    loadDriver(driverName);
    if (ASIOGetSampleRate(&previousRate) != ASE_OK) previousRate = 0.0;
    if (std::lround(previousRate) != std::lround(config.sampleRate)) {
        if (ASIOCanSampleRate(config.sampleRate) != ASE_OK || ASIOSetSampleRate(config.sampleRate) != ASE_OK) {
            throw std::runtime_error(driverName + " cannot run at " + rateText(config.sampleRate));
        }
    }
    BufferSizes sizes;
    if (ASIOGetBufferSize(&sizes.minimum, &sizes.maximum, &sizes.preferred, &sizes.granularity) != ASE_OK) {
        throw std::runtime_error(driverName + ": no buffer size");
    }
    frames = chooseBufferSize(sizes, config.bufferFrames);

    const std::uint32_t ins = config.inputChannels;
    const std::uint32_t outs = config.outputChannels;
    for (std::uint32_t i = 0; i < ins + outs; ++i) {
        ASIOBufferInfo b{};
        b.isInput = i < ins ? ASIOTrue : ASIOFalse;
        b.channelNum = static_cast<ASIOInt32>(i < ins ? i : i - ins);
        buffers.push_back(b);
        ASIOChannelInfo info{};
        info.channel = b.channelNum;
        info.isInput = b.isInput;
        if (ASIOGetChannelInfo(&info) != ASE_OK) throw std::runtime_error(driverName + ": cannot read channel formats");
        const auto format = sampleFormat(info.type);
        if (!format) throw std::runtime_error(driverName + ": unsupported sample format " + std::to_string(info.type));
        formats.push_back(*format);
    }
    if (ASIOCreateBuffers(buffers.data(), static_cast<ASIOInt32>(buffers.size()), static_cast<ASIOInt32>(frames),
                          &g_callbacks) != ASE_OK) {
        throw std::runtime_error(driverName + " refused a buffer of " + std::to_string(frames) + " frames");
    }
    buffersCreated = true;
    outputReady = ASIOOutputReady() == ASE_OK;
    inBuf.assign(ins, std::vector<float>(frames, 0.0f));
    outBuf.assign(outs, std::vector<float>(frames, 0.0f));
    for (auto& b : inBuf) inPtrs.push_back(b.data());
    for (auto& b : outBuf) outPtrs.push_back(b.data());
    setStreamActive(true);
    g_active.store(this, std::memory_order_release);
}

void AsioStream::Impl::close() noexcept {
    if (running) ASIOStop();
    running = false;
    if (g_active.load() == this) g_active.store(nullptr, std::memory_order_release);
    if (buffersCreated) ASIODisposeBuffers();
    buffersCreated = false;
    if (previousRate > 0.0 && std::lround(previousRate) != std::lround(config.sampleRate)) ASIOSetSampleRate(previousRate);
    unloadDriver();
    setStreamActive(false);
}

void AsioStream::Impl::process(ASIOInt32 index) noexcept {
    const auto t0 = std::chrono::steady_clock::now();
    const auto ins = static_cast<std::uint32_t>(inBuf.size());
    const auto outs = static_cast<std::uint32_t>(outBuf.size());
    for (std::uint32_t c = 0; c < ins; ++c) audio::toFloat(formats[c], buffers[c].buffers[index], 1, inBuf[c].data(), frames);
    callback.process(inPtrs.data(), ins, outPtrs.data(), outs, frames);
    for (std::uint32_t c = 0; c < outs; ++c) {
        audio::fromFloat(outBuf[c].data(), frames, formats[ins + c], buffers[ins + c].buffers[index], 1);
    }
    if (outputReady) ASIOOutputReady();
    callbacks.fetch_add(1, std::memory_order_relaxed);
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    atomicMax(maxCallbackNs, static_cast<std::uint64_t>(ns));
}

AsioStream::AsioStream(const audio::StreamConfig& config, audio::AudioCallback& callback)
    : impl_(std::make_unique<Impl>(config, callback)) {
    onHostThread([this] {
        try {
            impl_->open();
        } catch (...) {
            impl_->close();
            throw;
        }
    });
}

AsioStream::~AsioStream() {
    onHostThread([this] { impl_->close(); });
}

void AsioStream::start() {
    onHostThread([this] {
        if (impl_->running) return;
        if (ASIOStart() != ASE_OK) throw std::runtime_error(impl_->driverName + " did not start");
        impl_->running = true;
    });
}

void AsioStream::stop() noexcept {
    try {
        onHostThread([this] {
            if (impl_->running) ASIOStop();
            impl_->running = false;
        });
    } catch (...) {
    }
}

std::uint32_t AsioStream::bufferFrames() const noexcept { return impl_->frames; }
std::uint32_t AsioStream::maxFrames() const noexcept { return impl_->frames; }
double AsioStream::sampleRate() const noexcept { return impl_->config.sampleRate; }

audio::StreamStatus AsioStream::status() {
    audio::StreamStatus st;
    st.callbacks = impl_->callbacks.load();
    st.overloads = impl_->overloads.load();
    st.maxCallbackUs = static_cast<double>(impl_->maxCallbackNs.exchange(0)) / 1000.0;
    st.sampleRateChanged = impl_->resetRequested.load();
    return st;
}

} // namespace hep::asio::detail
