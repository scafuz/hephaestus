#include "hep/dsp/nam_processor.hpp"

#include "hep/dsp/fixed_latency_resampler.hpp"
#include "hep/dsp/nam_model_check.hpp"

#include "NAM/container.h"
#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "NAM/model_config.h"
#include "NAM/wavenet/model.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <vector>

namespace hep::dsp {

// NAM core registers its architectures from static objects in each .cpp. In a
// static library a translation unit nobody references is dropped together with
// its registration: this external (hence always emitted) table references the
// WaveNet and SlimmableContainer parsers so the linker keeps both.
using NamConfigParser = std::unique_ptr<nam::ModelConfig> (*)(const nlohmann::json&, double);
extern const NamConfigParser kNamArchitectureAnchors[2];
const NamConfigParser kNamArchitectureAnchors[2] = {&nam::wavenet::create_config, &nam::container::create_config};

namespace {

using json = nlohmann::json;

// Resampler design: pass band up to 86 % of the lower Nyquist, stop band from
// the lower Nyquist, 90 dB rejection (each direction).
constexpr double kPassFraction = 0.86;
constexpr double kStopbandDb = 90.0;


std::string stringField(const json& meta, const char* key) {
    const auto it = meta.find(key);
    return it != meta.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

std::optional<double> numberField(const json& meta, const char* key) {
    const auto it = meta.find(key);
    if (it == meta.end() || !it->is_number()) return std::nullopt;
    return it->get<double>();
}

NamMetadata readMetadata(const json& root, const nam_check::Summary& summary) {
    NamMetadata m;
    m.architecture = root["architecture"].get<std::string>();
    m.version = root["version"].get<std::string>();
    m.family = summary.a2 ? NamFamily::A2 : NamFamily::A1;
    m.sampleRate = summary.sampleRate;
    m.sampleRateKnown = summary.sampleRateKnown;
    const auto it = root.find("metadata");
    if (it == root.end() || !it->is_object()) return m;
    const json& meta = *it;
    m.loudnessDb = numberField(meta, "loudness");
    m.inputLevelDbu = numberField(meta, "input_level_dbu");
    m.outputLevelDbu = numberField(meta, "output_level_dbu");
    m.name = stringField(meta, "name");
    m.modeledBy = stringField(meta, "modeled_by");
    m.gearMake = stringField(meta, "gear_make");
    m.gearModel = stringField(meta, "gear_model");
    m.gearType = stringField(meta, "gear_type");
    m.toneType = stringField(meta, "tone_type");
    return m;
}

bool isWholeRate(double sr) {
    return std::isfinite(sr) && sr >= nam_check::Limits::kMinSampleRate && sr <= nam_check::Limits::kMaxSampleRate &&
           sr == std::floor(sr);
}

} // namespace

struct NamProcessor::Impl {
    std::unique_ptr<nam::DSP> model;
    NamMetadata meta;
    double hostRate = 48000.0;
    std::uint32_t maxBlock = 0;
    bool resampling = false;
    std::uint32_t latency = 0;
    FixedLatencyResampler up;   // host → model rate
    FixedLatencyResampler down; // model → host rate
    std::vector<float> modelIn;
    std::vector<float> modelOut;
    std::vector<float> downScratch;
    // The down converter can deliver host output n+1 (rarely n+2) as soon as host
    // input n is in: early outputs wait here, so out[n] is always output n.
    std::vector<float> early;
    std::uint32_t earlyHead = 0;
    std::uint32_t earlyCount = 0;
    std::uint32_t upMaxPerInput = 1;

    std::string prepare(std::uint32_t hostRateHz, std::uint32_t modelRateHz);
    void processSameRate(const float* in, float* out, std::uint32_t frames) noexcept;
    void processResampled(const float* in, float* out, std::uint32_t frames) noexcept;
    std::uint32_t runModel(std::uint32_t count, float* out, std::uint32_t written, std::uint32_t limit) noexcept;
    std::uint32_t drainEarly(float* out, std::uint32_t written, std::uint32_t limit) noexcept;
};

std::string NamProcessor::Impl::prepare(std::uint32_t hostRateHz, std::uint32_t modelRateHz) {
    std::uint32_t modelMax = maxBlock;
    resampling = hostRateHz != modelRateHz;
    if (resampling) {
        const double lowNyquist = 0.5 * std::min(hostRateHz, modelRateHz);
        const auto d = FixedLatencyResampler::design(kPassFraction * lowNyquist, lowNyquist, kStopbandDb, hostRateHz);
        if (!up.configure(hostRateHz, modelRateHz, d) || !down.configure(modelRateHz, hostRateHz, d)) {
            return "unsupported host sample rate " + std::to_string(hostRateHz) + " Hz for a " +
                   std::to_string(modelRateHz) + " Hz model (ratio too complex)";
        }
        latency = 2 * static_cast<std::uint32_t>(std::lround(d.delaySeconds * hostRateHz));
        upMaxPerInput = up.maxOutputsPerInput();
        const double ratio = static_cast<double>(modelRateHz) / hostRateHz;
        modelMax = static_cast<std::uint32_t>(std::ceil(maxBlock * ratio)) + upMaxPerInput + 1;
        downScratch.assign(down.maxOutputsPerInput(), 0.0f);
        early.assign(2 * down.maxOutputsPerInput() + (hostRateHz + modelRateHz - 1) / modelRateHz + 4, 0.0f);
    }
    modelIn.assign(modelMax, 0.0f);
    modelOut.assign(modelMax, 0.0f);
    model->Reset(static_cast<double>(modelRateHz), static_cast<int>(modelMax)); // allocates, prewarms
    return {};
}

void NamProcessor::Impl::processSameRate(const float* in, float* out, std::uint32_t frames) noexcept {
    const auto chunkMax = static_cast<std::uint32_t>(modelIn.size());
    for (std::uint32_t done = 0; done < frames;) {
        const std::uint32_t n = std::min(chunkMax, frames - done);
        std::copy_n(in + done, n, modelIn.data());
        float* ip = modelIn.data();
        float* op = modelOut.data();
        model->process(&ip, &op, static_cast<int>(n));
        std::copy_n(modelOut.data(), n, out + done);
        done += n;
    }
}

std::uint32_t NamProcessor::Impl::drainEarly(float* out, std::uint32_t written, std::uint32_t limit) noexcept {
    const auto capacity = static_cast<std::uint32_t>(early.size());
    while (earlyCount > 0 && written < limit) {
        out[written++] = early[earlyHead];
        earlyHead = (earlyHead + 1) % capacity;
        --earlyCount;
    }
    return written;
}

// Runs `count` model-rate samples through NAM and the down converter. Host
// outputs go to out[written…limit) in order (limit = host inputs consumed so
// far), the rest to the early queue. Returns the new `written`.
std::uint32_t NamProcessor::Impl::runModel(std::uint32_t count, float* out, std::uint32_t written,
                                           std::uint32_t limit) noexcept {
    float* ip = modelIn.data();
    float* op = modelOut.data();
    if (count > 0) model->process(&ip, &op, static_cast<int>(count));
    const auto capacity = static_cast<std::uint32_t>(early.size());
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t produced = down.push(modelOut[i], downScratch.data());
        for (std::uint32_t j = 0; j < produced && earlyCount < capacity; ++j) {
            early[(earlyHead + earlyCount++) % capacity] = downScratch[j];
        }
        written = drainEarly(out, written, limit);
    }
    return drainEarly(out, written, limit);
}

void NamProcessor::Impl::processResampled(const float* in, float* out, std::uint32_t frames) noexcept {
    const auto capacity = static_cast<std::uint32_t>(modelIn.size());
    std::uint32_t pending = 0;
    std::uint32_t written = 0;
    for (std::uint32_t k = 0; k < frames; ++k) {
        pending += up.push(in[k], modelIn.data() + pending);
        if (pending + upMaxPerInput > capacity) {
            written = runModel(pending, out, written, k + 1); // writes only out[≤ k]: safe in place
            pending = 0;
        }
    }
    written = runModel(pending, out, written, frames);
    // Output n is always ready once input n is in, so this never runs.
    std::fill(out + written, out + frames, 0.0f);
}

NamProcessor::CreateResult NamProcessor::create(std::string_view namJson, double hostSampleRate,
                                                std::uint32_t maxBlock) {
    if (!isWholeRate(hostSampleRate)) return {nullptr, "host sample rate must be a whole number of Hz, 8–384 kHz"};
    if (maxBlock == 0 || maxBlock > kMaxBlockLimit) {
        return {nullptr, "max block must be between 1 and " + std::to_string(kMaxBlockLimit)};
    }
    if (namJson.size() > kMaxFileBytes) return {nullptr, ".nam file too large"};
    try {
        const json root = json::parse(namJson.begin(), namJson.end());
        nam_check::Summary summary;
        if (auto err = nam_check::check(root, summary); !err.empty()) return {nullptr, "invalid .nam model: " + err};

        for (const char* arch : {"WaveNet", "SlimmableContainer"}) {
            if (!nam::ConfigParserRegistry::instance().has(arch)) return {nullptr, std::string(arch) + " not linked"};
        }
        auto impl = std::make_unique<Impl>();
        impl->meta = readMetadata(root, summary);
        impl->hostRate = hostSampleRate;
        impl->maxBlock = maxBlock;
        impl->model = nam::get_dsp(root);
        if (!impl->model || impl->model->NumInputChannels() != 1 || impl->model->NumOutputChannels() != 1) {
            return {nullptr, "invalid .nam model: not a mono model"};
        }
        const auto hostHz = static_cast<std::uint32_t>(hostSampleRate);
        const auto modelHz = static_cast<std::uint32_t>(summary.sampleRate);
        if (auto err = impl->prepare(hostHz, modelHz); !err.empty()) return {nullptr, err};
        std::unique_ptr<NamProcessor> processor(new NamProcessor(std::move(impl)));
        processor->reset();
        return {std::move(processor), {}};
    } catch (const json::parse_error& e) {
        return {nullptr, std::string("invalid .nam file: not valid JSON (") + e.what() + ")"};
    } catch (const std::exception& e) {
        return {nullptr, std::string("could not load .nam model: ") + e.what()};
    }
}

NamProcessor::NamProcessor(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamProcessor::~NamProcessor() = default;

void NamProcessor::process(const float* in, float* out, std::uint32_t frames) noexcept {
    if (frames == 0) return;
    if (impl_->resampling) {
        impl_->processResampled(in, out, frames);
    } else {
        impl_->processSameRate(in, out, frames);
    }
}

void NamProcessor::reset() noexcept {
    // WaveNet and the A2 fast path keep their prewarmed state cached after the
    // first prewarm (done in create()), so this restores it without allocating.
    const float silence = 0.0f;
    float settled = 0.0f;
    impl_->model->prewarm(&silence, &settled);
    if (impl_->resampling) {
        impl_->up.reset(0.0f);
        impl_->down.reset(settled); // model output for silence: no start-up step
        impl_->earlyHead = 0;
        impl_->earlyCount = 0;
    }
}

std::uint32_t NamProcessor::latencySamples() const noexcept { return impl_->latency; }
const NamMetadata& NamProcessor::metadata() const noexcept { return impl_->meta; }
double NamProcessor::hostSampleRate() const noexcept { return impl_->hostRate; }
std::uint32_t NamProcessor::maxBlock() const noexcept { return impl_->maxBlock; }

} // namespace hep::dsp
