// A WASAPI stream: one render endpoint (the clock, exclusive and event-driven)
// and optionally one capture endpoint (exclusive, polled on the same thread).

#include "stream.hpp"

#include "com_util.hpp"

#include "hep/audio/capture_fifo.hpp"

#include <avrt.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

namespace hep::wasapi::detail {
namespace {

constexpr DWORD kEventTimeoutMs = 2000;     // no event for this long: the device is gone
constexpr std::uint32_t kCaptureBuffers = 4; // capture buffer, in render periods
constexpr std::uint32_t kFifoPeriods = 8;    // fifo capacity, in render periods
constexpr std::uint32_t kFifoTrimPeriods = 2; // above this the input latency is cut back to one period

struct Endpoint {
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    audio::SampleFormat format = audio::SampleFormat::Float32;
    std::uint32_t channels = 0;
    std::uint32_t bufferFrames = 0;
    std::string name;
};

HRESULT initialize(IAudioClient* client, const ExclusiveFormat& format, bool eventDriven, REFERENCE_TIME period) {
    const REFERENCE_TIME duration = eventDriven ? period : period * kCaptureBuffers;
    return client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, eventDriven ? AUDCLNT_STREAMFLAGS_EVENTCALLBACK : 0, duration,
                              period, reinterpret_cast<const WAVEFORMATEX*>(&format.wave), nullptr);
}

// Opens `uid` in exclusive mode at `rate` with a period of about `frames`.
Endpoint openEndpoint(IMMDeviceEnumerator* e, const std::string& uid, double rate, std::uint32_t frames,
                      bool eventDriven) {
    Endpoint ep;
    check(e->GetDevice(wide(uid).c_str(), &ep.device), "open audio device");
    ep.name = friendlyName(ep.device.Get());
    ep.client = activateClient(ep.device.Get());
    const MixFormat mix = mixFormat(ep.client.Get());
    const auto format = exclusiveFormat(ep.client.Get(), mix, rate);
    if (!format) {
        throw std::runtime_error(ep.name + ": exclusive mode at " + std::to_string(static_cast<long>(rate)) +
                                 " Hz refused (another rate, or allow exclusive control in the Sound settings)");
    }
    ep.format = format->format;
    ep.channels = mix.channels;
    REFERENCE_TIME period = framesToHns(frames, rate);
    HRESULT hr = initialize(ep.client.Get(), *format, eventDriven, period);
    if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) { // the documented retry with the size the device can do
        UINT32 aligned = 0;
        check(ep.client->GetBufferSize(&aligned), ep.name.c_str());
        period = framesToHns(eventDriven ? aligned : aligned / kCaptureBuffers, rate);
        ep.client = activateClient(ep.device.Get());
        hr = initialize(ep.client.Get(), *format, eventDriven, period);
    }
    check(hr, ep.name.c_str());
    UINT32 size = 0;
    check(ep.client->GetBufferSize(&size), ep.name.c_str());
    ep.bufferFrames = size;
    return ep;
}

void atomicMax(std::atomic<std::uint64_t>& target, std::uint64_t value) noexcept {
    std::uint64_t prev = target.load(std::memory_order_relaxed);
    while (value > prev && !target.compare_exchange_weak(prev, value, std::memory_order_relaxed)) {
    }
}

struct Handle {
    HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Handle() {
        if (h == nullptr) throw std::runtime_error("cannot create an event");
    }
    ~Handle() { CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

// "pair:<capture>|<render>" or a single render endpoint id.
void splitUid(const std::string& uid, std::string& capture, std::string& render) {
    constexpr std::string_view kPair = "pair:";
    if (uid.rfind(kPair, 0) != 0) {
        render = uid;
        return;
    }
    const auto bar = uid.find('|', kPair.size());
    if (bar == std::string::npos) throw std::runtime_error("malformed device pair: " + uid);
    capture = uid.substr(kPair.size(), bar - kPair.size());
    render = uid.substr(bar + 1);
}

} // namespace

struct WasapiStream::Impl {
    Impl(const audio::StreamConfig& cfg, audio::AudioCallback& cb) : config(cfg), callback(cb) {}

    void open();
    void run() noexcept;
    bool cycle() noexcept; // false: the device is gone
    bool drainCapture(std::uint32_t& lost) noexcept;

    ComScope com; // first: outlives every COM object below
    audio::StreamConfig config;
    audio::AudioCallback& callback;
    ComPtr<IMMDeviceEnumerator> devices;
    Endpoint render;
    Endpoint capture;
    bool hasCapture = false;
    ComPtr<IAudioRenderClient> renderClient;
    ComPtr<IAudioCaptureClient> captureClient;
    Handle renderEvent;
    Handle stopEvent;
    std::thread thread;
    bool running = false;

    audio::CaptureFifo fifo;
    bool inputPrimed = false; // the first capture packet arrived: missing frames count from now on
    std::vector<std::vector<float>> inBuf;
    std::vector<std::vector<float>> outBuf;
    std::vector<float*> inPtrs; // written by the fifo, read by the callback
    std::vector<float*> outPtrs;

    std::atomic<std::uint64_t> callbacks{0};
    std::atomic<std::uint64_t> overloads{0};
    std::atomic<std::uint64_t> maxCallbackNs{0};
    std::atomic<bool> alive{true};
};

void WasapiStream::Impl::open() {
    std::string captureUid;
    std::string renderUid;
    splitUid(config.device.uid, captureUid, renderUid);
    if (config.outputChannels == 0) throw std::runtime_error("WASAPI needs an output device: it is the clock");
    devices = enumerator();
    render = openEndpoint(devices.Get(), renderUid, config.sampleRate, config.bufferFrames, true);
    check(render.client->SetEventHandle(renderEvent.h), render.name.c_str());
    check(render.client->GetService(IID_PPV_ARGS(&renderClient)), render.name.c_str());
    hasCapture = !captureUid.empty() && config.inputChannels > 0;
    if (hasCapture) {
        capture = openEndpoint(devices.Get(), captureUid, config.sampleRate, render.bufferFrames, false);
        check(capture.client->GetService(IID_PPV_ARGS(&captureClient)), capture.name.c_str());
    }
    const std::uint32_t frames = render.bufferFrames;
    fifo.prepare(hasCapture ? capture.channels : 0, frames * kFifoPeriods);
    inBuf.assign(hasCapture ? capture.channels : 0, std::vector<float>(frames, 0.0f));
    outBuf.assign(render.channels, std::vector<float>(frames, 0.0f));
    for (auto& b : inBuf) inPtrs.push_back(b.data());
    for (auto& b : outBuf) outPtrs.push_back(b.data());
}

bool WasapiStream::Impl::drainCapture(std::uint32_t& lost) noexcept {
    for (;;) {
        UINT32 packet = 0;
        if (FAILED(captureClient->GetNextPacketSize(&packet))) return false;
        if (packet == 0) return true;
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        if (FAILED(captureClient->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return false;
        lost += (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 ? fifo.pushSilence(frames) : fifo.push(capture.format, data, frames);
        if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0 && inputPrimed) ++lost;
        captureClient->ReleaseBuffer(frames);
        inputPrimed = inputPrimed || frames > 0;
    }
}

bool WasapiStream::Impl::cycle() noexcept {
    const auto t0 = std::chrono::steady_clock::now();
    const std::uint32_t frames = render.bufferFrames;
    std::uint32_t lost = 0;
    if (hasCapture) {
        if (!drainCapture(lost)) return false;
        const std::uint32_t missing = fifo.pop(inPtrs.data(), frames);
        if (inputPrimed) lost += missing;
        if (fifo.size() > frames * kFifoTrimPeriods) lost += fifo.trimTo(frames);
    }
    BYTE* out = nullptr;
    if (FAILED(renderClient->GetBuffer(frames, &out))) return false;
    callback.process(inPtrs.data(), static_cast<std::uint32_t>(inPtrs.size()), outPtrs.data(),
                     static_cast<std::uint32_t>(outPtrs.size()), frames);
    const std::uint32_t sampleBytes = audio::bytesPerSample(render.format);
    for (std::uint32_t c = 0; c < render.channels; ++c) {
        audio::fromFloat(outBuf[c].data(), frames, render.format, out + std::size_t{sampleBytes} * c, render.channels);
    }
    if (FAILED(renderClient->ReleaseBuffer(frames, 0))) return false;
    if (lost > 0) overloads.fetch_add(1, std::memory_order_relaxed);
    callbacks.fetch_add(1, std::memory_order_relaxed);
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    atomicMax(maxCallbackNs, static_cast<std::uint64_t>(ns));
    return true;
}

void WasapiStream::Impl::run() noexcept {
    ComScope threadCom;
    DWORD taskIndex = 0;
    HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    const HANDLE waits[] = {stopEvent.h, renderEvent.h};
    for (;;) {
        const DWORD r = WaitForMultipleObjects(2, waits, FALSE, kEventTimeoutMs);
        if (r == WAIT_OBJECT_0) break;
        if (r != WAIT_OBJECT_0 + 1 || !cycle()) {
            alive.store(false);
            break;
        }
    }
    if (task != nullptr) AvRevertMmThreadCharacteristics(task);
}

WasapiStream::WasapiStream(const audio::StreamConfig& config, audio::AudioCallback& callback)
    : impl_(std::make_unique<Impl>(config, callback)) {
    impl_->open();
}

WasapiStream::~WasapiStream() { stop(); }

void WasapiStream::start() {
    Impl& s = *impl_;
    if (s.running) return;
    BYTE* silence = nullptr; // the first period goes out silent, as WASAPI expects before Start
    check(s.renderClient->GetBuffer(s.render.bufferFrames, &silence), s.render.name.c_str());
    check(s.renderClient->ReleaseBuffer(s.render.bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT), s.render.name.c_str());
    s.fifo.reset();
    s.inputPrimed = false;
    if (s.hasCapture) check(s.capture.client->Start(), s.capture.name.c_str());
    const HRESULT hr = s.render.client->Start();
    if (FAILED(hr)) {
        if (s.hasCapture) s.capture.client->Stop();
        fail(s.render.name.c_str(), hr);
    }
    ResetEvent(s.stopEvent.h);
    s.thread = std::thread([&s] { s.run(); });
    s.running = true;
}

void WasapiStream::stop() noexcept {
    Impl& s = *impl_;
    if (!s.running) return;
    SetEvent(s.stopEvent.h);
    if (s.thread.joinable()) s.thread.join();
    s.render.client->Stop();
    s.render.client->Reset();
    if (s.hasCapture) {
        s.capture.client->Stop();
        s.capture.client->Reset();
    }
    s.running = false;
}

std::uint32_t WasapiStream::bufferFrames() const noexcept { return impl_->render.bufferFrames; }
std::uint32_t WasapiStream::maxFrames() const noexcept { return impl_->render.bufferFrames; }
double WasapiStream::sampleRate() const noexcept { return impl_->config.sampleRate; }

audio::StreamStatus WasapiStream::status() {
    audio::StreamStatus st;
    st.callbacks = impl_->callbacks.load();
    st.overloads = impl_->overloads.load();
    st.maxCallbackUs = static_cast<double>(impl_->maxCallbackNs.exchange(0)) / 1000.0;
    st.deviceAlive = impl_->alive.load();
    return st;
}

} // namespace hep::wasapi::detail
