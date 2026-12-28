#include "hep/engine/nodes/feedback_node.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kNotchRampMs = 30.0;
constexpr double kPolarityRampMs = 10.0;
constexpr double kMaxBinHz = 12.0;
constexpr std::uint32_t kMinFft = 4096, kMaxFft = 16384;
constexpr double kLowestHz = 60.0, kHighestHz = 12000.0;
constexpr double kFirstCutDb = 6.0, kStepDb = 3.0, kFadeDbPerSecond = 3.0;
constexpr double kLowCutOffHz = 20.0;
constexpr double kManualQ = 5.0;
constexpr std::uint32_t kNearBins = 4, kFarBins = 12; // neighbours compared with a peak
constexpr float kSameTrackBins = 1.5f;
constexpr float kSilenceDb = -200.0f;
// Notch widths in octaves: 1/20, 1/10, 1/5.
constexpr double kWidthOctaves[] = {0.05, 0.1, 0.2};

double qForOctaves(double octaves) {
    const double r = std::exp2(octaves);
    return std::sqrt(r) / (r - 1.0);
}

double lerp(double a, double b, double t) { return a + (b - a) * t; }

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = FeedbackNode::kTypeId;
    d.name = "Anti-Feedback";
    d.category = "filter";
    d.description = "Finds feedback and notches it out; manual notch, low cut and polarity for acoustic instruments";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("mode", "Mode", {"Live", "Fixed", "Off"}, 0)
            .withDescription("Live: finds feedback and releases notches it no longer needs. Fixed: keeps the notches "
                             "found, searches no more (after a soundcheck). Off: notches bypassed, remembered"),
        continuousParam("sensitivity", "Sensitivity", "%", 0.0, 100.0, 50.0, 0.0).withDecimals(0)
            .withDescription("Higher catches feedback sooner and quieter, with more risk of notching a held note"),
        continuousParam("depth", "Max depth", "dB", 6.0, 30.0, 18.0, 0.0).withStep(1.0)
            .withDescription("How deep a notch may go while feedback persists"),
        triggerParam("clear", "Clear").withDescription("Forget every notch found"),
        enumParam("width", "Width", {"Narrow", "Normal", "Wide"}, 1).withGroup("Auto")
            .withDescription("Notch width: 1/20, 1/10 or 1/5 of an octave"),
        continuousParam("release", "Release", "s", 5.0, 300.0, 60.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Auto")
            .withDescription("Live: how long a notch stays once its feedback has stopped, before fading out"),
        boolParam("phase", "Phase", false, kPolarityRampMs).withGroup("Manual")
            .withDescription("Invert the polarity: often moves low feedback away"),
        continuousParam("low_cut", "Low cut", "Hz", kLowCutOffHz, 400.0, kLowCutOffHz, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Manual")
            .withDescription("12 dB/oct high-pass against boom; 20 Hz is off"),
        continuousParam("notch_freq", "Notch freq", "Hz", 40.0, 1000.0, 100.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Manual")
            .withDescription("Body resonance to tame, usually 80–250 Hz"),
        continuousParam("notch_depth", "Notch depth", "dB", 0.0, 24.0, 0.0, kSmoothingMs).withStep(0.5)
            .withGroup("Manual").withDescription("Cut at the notch frequency; 0 is off"),
    };
    d.meters = {
        {"notches", "Notches", "", MeterKind::Value, 0.0, static_cast<double>(FeedbackNode::kNotches)},
        {"freq", "Last", "Hz", MeterKind::Value, 0.0, kHighestHz},
        {"cut", "Cut", "dB", MeterKind::GainReduction, -30.0, 0.0},
    };
    return d;
}

std::uint32_t fftSizeFor(double sampleRate) {
    std::uint32_t n = kMinFft;
    while (sampleRate / n > kMaxBinHz && n < kMaxFft) n *= 2;
    return n;
}

} // namespace

FeedbackNode::FeedbackNode() : descriptor_(makeDescriptor()) {
    polarity_.snapTo(1.0);
    lowCut_.snapTo(kLowCutOffHz);
    manualFreq_.snapTo(100.0);
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) {
        if (p != kClear) setParam(p, descriptor_.params[p].defaultValue);
    }
}

std::unique_ptr<Node> FeedbackNode::create(const NodeConfig&) { return std::make_unique<FeedbackNode>(); }

void FeedbackNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    fftSize_ = fftSizeFor(sampleRate_);
    fft_.emplace(fftSize_);
    ring_.allocate(fftSize_);
    frame_.allocate(fftSize_);
    bins_.allocate(fftSize_);
    window_.allocate(fftSize_);
    for (std::uint32_t i = 0; i < fftSize_; ++i)
        window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / fftSize_));
    // A full-scale sine through the Hann window peaks at N/4: call that 0 dB.
    levelOffsetDb_ = static_cast<float>(20.0 * std::log10(fftSize_ / 4.0));
    const double binHz = sampleRate_ / fftSize_;
    loBin_ = std::max<std::uint32_t>(kNearBins, static_cast<std::uint32_t>(std::ceil(kLowestHz / binHz)));
    hiBin_ = std::min(static_cast<std::uint32_t>(std::min(kHighestHz, 0.45 * sampleRate_) / binHz),
                      fftSize_ / 2 - kFarBins - 1);
    // Display bands: edges halfway (in log) between centres, at least one bin each.
    for (std::uint32_t k = 0; k <= Analysis::kBands; ++k) {
        const double edgeHz = analysis_.bandHz(0) * std::pow(analysis_.hiHz / analysis_.loHz, (k - 0.5) / (Analysis::kBands - 1));
        bandEdges_[k] = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(edgeHz / binHz)), 1, fftSize_ / 2 - 1);
    }
    for (auto& b : analysis_.bandsDb) b.store(kSilenceDb, std::memory_order_relaxed);
    polarity_.prepare(sampleRate_, kPolarityRampMs);
    lowCut_.prepare(sampleRate_, kSmoothingMs);
    manualFreq_.prepare(sampleRate_, kSmoothingMs);
    manualDepth_.prepare(sampleRate_, kSmoothingMs);
    for (Notch& n : notches_) n.applied.prepare(sampleRate_, kNotchRampMs);
}

void FeedbackNode::forgetAll() noexcept {
    for (Notch& n : notches_) {
        n.depthDb = 0.0;
        n.pendingFreq = 0.0;
        n.applied.setTarget(0.0);
    }
    tracks_ = {};
}

void FeedbackNode::reset() noexcept {
    forgetAll();
    for (Notch& n : notches_) {
        n.applied.snapTo(0.0);
        n.filter.reset();
        n.dirty = false;
    }
    polarity_.snapTo(polarity_.target());
    lowCut_.snapTo(lowCut_.target());
    manualFreq_.snapTo(manualFreq_.target());
    manualDepth_.snapTo(manualDepth_.target());
    lowCutFilter_.reset();
    manualFilter_.reset();
    manualDirty_ = true;
    control_.reset();
    ring_.zero();
    ringPos_ = 0;
    sinceHop_ = 0;
    samples_ = 0;
    publishMeters();
    setMeter(kMeterFreq, 0.0f);
}

void FeedbackNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= descriptor_.params.size()) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    switch (paramIndex) {
    case kMode: mode_ = static_cast<Mode>(static_cast<int>(std::lround(v))); break;
    case kSensitivity: sensitivity_ = v / 100.0; break;
    case kDepth:
        maxDepthDb_ = v;
        for (Notch& n : notches_) n.depthDb = std::min(n.depthDb, maxDepthDb_);
        break;
    case kClear:
        if (v >= 0.5) forgetAll();
        break;
    case kWidth:
        notchQ_ = qForOctaves(kWidthOctaves[std::lround(v)]);
        for (Notch& n : notches_) n.dirty = true;
        break;
    case kRelease: releaseSeconds_ = v; break;
    case kPhase: polarity_.setTarget(v >= 0.5 ? -1.0 : 1.0); break;
    case kLowCut: lowCut_.setTarget(v); break;
    case kNotchFreq: manualFreq_.setTarget(v); break;
    case kNotchDepth: manualDepth_.setTarget(v); break;
    default: break;
    }
}

// --- analysis ----------------------------------------------------------------

FeedbackNode::Thresholds FeedbackNode::thresholds() const noexcept {
    const double s = sensitivity_;
    return {
        static_cast<float>(lerp(-35.0, -55.0, s)), // a peak quieter than this is not feedback
        static_cast<float>(lerp(30.0, 14.0, s)),   // how far above its neighbours
        static_cast<float>(lerp(24.0, 12.0, s)),   // how far above its harmonics and subharmonics
        static_cast<float>(lerp(0.5, 2.0, s)),     // how much it may decay over the window
        static_cast<std::uint32_t>(std::lround(lerp(12.0, 4.0, s))), // frames it must last
    };
}

void FeedbackNode::analyse() noexcept {
    for (std::uint32_t j = 0; j < fftSize_; ++j) {
        std::uint32_t r = ringPos_ + j;
        if (r >= fftSize_) r -= fftSize_;
        frame_[j] = ring_[r] * window_[j];
    }
    fft_->forwardOrdered(frame_.data(), bins_.data());
    const std::uint32_t half = fftSize_ / 2;
    spectrum_[0] = kSilenceDb;
    spectrum_[half] = kSilenceDb;
    for (std::uint32_t k = 1; k < half; ++k) {
        const float re = bins_[2 * k], im = bins_[2 * k + 1];
        spectrum_[k] = 10.0f * std::log10(re * re + im * im + 1e-30f) - levelOffsetDb_;
    }
    const Thresholds t = thresholds();
    std::array<Peak, kCandidates> peaks{};
    const std::uint32_t count = findPeaks(peaks, t);
    follow(peaks, count, t);
    publishAnalysis();
}

void FeedbackNode::publishAnalysis() noexcept {
    for (std::uint32_t k = 0; k < Analysis::kBands; ++k) {
        const std::uint32_t first = bandEdges_[k];
        const std::uint32_t end = std::max(bandEdges_[k + 1], first + 1);
        float peak = kSilenceDb;
        for (std::uint32_t b = first; b < end; ++b) peak = std::max(peak, levelAt(b));
        analysis_.bandsDb[k].store(peak, std::memory_order_relaxed);
    }
    for (std::uint32_t m = 0; m < kNotches; ++m) {
        const Notch& n = notches_[m];
        const bool shown = n.depthDb > 0.0 || n.applied.current() > 0.0;
        analysis_.markHz[m].store(shown ? static_cast<float>(n.freq) : 0.0f, std::memory_order_relaxed);
        analysis_.markDb[m].store(shown ? static_cast<float>(-n.applied.current()) : 0.0f, std::memory_order_relaxed);
    }
}

std::uint32_t FeedbackNode::findPeaks(std::array<Peak, kCandidates>& peaks, const Thresholds& t) const noexcept {
    std::uint32_t count = 0;
    for (std::uint32_t k = loBin_; k <= hiBin_; ++k) {
        const float l = levelAt(k);
        if (l < t.floorDb) continue;
        if (l <= levelAt(k - 1) || l < levelAt(k + 1) || l <= levelAt(k - 2) || l < levelAt(k + 2)) continue;
        if (!isolated(k, l, t)) continue;
        // Parabola through the three bins (dB): position and height of the true peak.
        const float a = levelAt(k - 1), c = levelAt(k + 1);
        const float den = a - 2.0f * l + c;
        const float d = den < 0.0f ? std::clamp(0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
        const Peak peak{static_cast<float>(k) + d, l - 0.25f * (a - c) * d};
        if (count < kCandidates) {
            peaks[count++] = peak;
        } else {
            auto weakest = std::min_element(peaks.begin(), peaks.end(),
                                            [](const Peak& x, const Peak& y) { return x.level < y.level; });
            if (weakest->level < peak.level) *weakest = peak;
        }
    }
    return count;
}

// Feedback stands alone: far above the bins around it, and not part of a
// harmonic series. A partial n·f0 of a played note has the partials next to
// it, at f·(n±1)/n, and its fundamental; a note has its octave above. Clipped
// feedback adds mostly odd harmonics, so 3f is not held against it.
bool FeedbackNode::isolated(std::uint32_t k, float level, const Thresholds& t) const noexcept {
    double sum = 0.0;
    std::uint32_t n = 0;
    for (std::uint32_t off = kNearBins; off <= kFarBins; ++off) {
        if (k > off) {
            sum += std::pow(10.0, static_cast<double>(levelAt(k - off)) / 10.0);
            ++n;
        }
        sum += std::pow(10.0, static_cast<double>(levelAt(k + off)) / 10.0);
        ++n;
    }
    const auto neighbours = static_cast<float>(10.0 * std::log10(sum / n + 1e-30));
    if (level - neighbours < t.neighbourDb) return false;
    const std::uint32_t half = fftSize_ / 2;
    static constexpr double kRelatives[] = {
        0.5, 1.0 / 3.0, 2.0,                    // fundamental, octave above
        1.5, 2.0 / 3.0, 4.0 / 3.0, 3.0 / 4.0,   // neighbouring partials, n = 2..6
        5.0 / 4.0, 4.0 / 5.0, 6.0 / 5.0, 5.0 / 6.0, 7.0 / 6.0,
    };
    for (const double ratio : kRelatives) {
        const auto kk = static_cast<std::uint32_t>(std::lround(k * ratio));
        if (kk < 2 || kk + 2 > half) continue;
        const float h = std::max({levelAt(kk - 1), levelAt(kk), levelAt(kk + 1)});
        if (level - h < t.harmonicDb) return false;
    }
    return true;
}

void FeedbackNode::follow(const std::array<Peak, kCandidates>& peaks, std::uint32_t count, const Thresholds& t) noexcept {
    for (Track& tr : tracks_) tr.seen = false;
    const double binHz = sampleRate_ / fftSize_;
    for (std::uint32_t i = 0; i < count; ++i) {
        const Peak& p = peaks[i];
        Track* track = nullptr;
        for (Track& tr : tracks_) {
            if (tr.active && !tr.seen && std::fabs(tr.bin - p.bin) <= kSameTrackBins) track = &tr;
        }
        if (track == nullptr) {
            auto free = std::find_if(tracks_.begin(), tracks_.end(), [](const Track& tr) { return !tr.active; });
            if (free == tracks_.end()) continue;
            *free = Track{true, true, p.bin, 1, p.level, p.level};
            continue;
        }
        track->seen = true;
        track->bin = p.bin;
        track->last = p.level;
        if (++track->frames < t.frames) continue;
        // A window long enough: feedback holds or grows, a played note decays.
        if (track->last - track->first >= -t.decayDb) trigger(static_cast<double>(p.bin) * binHz);
        track->frames = 1;
        track->first = track->last;
    }
    for (Track& tr : tracks_) {
        if (!tr.seen) tr.active = false;
    }
}

// --- notches -----------------------------------------------------------------

std::optional<std::uint32_t> FeedbackNode::notchNear(double hz) const noexcept {
    const double binOctaves = std::log2((hz + sampleRate_ / fftSize_ * static_cast<double>(kSameTrackBins)) / hz);
    const double reach = std::max(0.5 / notchQ_, binOctaves);
    for (std::uint32_t i = 0; i < kNotches; ++i) {
        const Notch& n = notches_[i];
        if (n.depthDb > 0.0 && n.pendingFreq == 0.0 && std::fabs(std::log2(hz / n.freq)) <= reach) return i;
    }
    return std::nullopt;
}

void FeedbackNode::startNotch(Notch& n, double hz) noexcept {
    n.freq = hz;
    n.depthDb = std::min(kFirstCutDb, maxDepthDb_);
    n.pendingFreq = 0.0;
    n.lastTrigger = now();
    n.filter.reset();
    n.filter.setCoeffs({}); // flat until the first control tick
    n.dirty = true;
}

void FeedbackNode::trigger(double hz) noexcept {
    setMeter(kMeterFreq, static_cast<float>(hz));
    if (auto i = notchNear(hz)) {
        Notch& n = notches_[*i];
        n.depthDb = std::min(n.depthDb + kStepDb, maxDepthDb_);
        n.lastTrigger = now();
        return;
    }
    auto free = std::find_if(notches_.begin(), notches_.end(), [](const Notch& n) { return !n.inUse(); });
    if (free != notches_.end()) {
        startNotch(*free, hz);
        return;
    }
    // All in use: give up the one feedback asked for least recently; it fades, then moves.
    Notch* oldest = nullptr;
    for (Notch& n : notches_) {
        if (n.pendingFreq == 0.0 && (oldest == nullptr || n.lastTrigger < oldest->lastTrigger)) oldest = &n;
    }
    if (oldest == nullptr) return;
    oldest->pendingFreq = hz;
    oldest->depthDb = 0.0;
    oldest->lastTrigger = now();
}

// Once per analysis hop, in every mode: release, retune, what is applied.
void FeedbackNode::updateNotches() noexcept {
    const double hop = static_cast<double>(fftSize_ / 2) / sampleRate_;
    for (Notch& n : notches_) {
        if (mode_ == Mode::Live && n.depthDb > 0.0 && now() - n.lastTrigger > releaseSeconds_)
            n.depthDb = std::max(0.0, n.depthDb - kFadeDbPerSecond * hop);
        if (n.pendingFreq > 0.0 && n.applied.current() == 0.0 && !n.applied.isSmoothing()) startNotch(n, n.pendingFreq);
        const double target = mode_ == Mode::Off || n.pendingFreq > 0.0 ? 0.0 : n.depthDb;
        n.applied.setTarget(target);
    }
}

void FeedbackNode::publishMeters() noexcept {
    float inUse = 0.0f;
    double deepest = 0.0;
    for (const Notch& n : notches_) {
        if (n.inUse()) inUse += 1.0f;
        deepest = std::max(deepest, n.applied.current());
    }
    setMeter(kMeterNotches, inUse);
    setMeter(kMeterCut, deepest > 0.0 ? static_cast<float>(-deepest) : 0.0f);
}

// --- audio -------------------------------------------------------------------

void FeedbackNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    namespace rbj = dsp::rbj;
    const float* x = in.channels[0];
    float* y = out.channels[0];
    const std::uint32_t hop = fftSize_ / 2;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const bool tick = control_.tick();
        const bool lowCutMoving = lowCut_.isSmoothing();
        const bool manualMoving = manualFreq_.isSmoothing() || manualDepth_.isSmoothing();
        lowCut_.next();
        manualFreq_.next();
        manualDepth_.next();
        if (tick && (lowCutMoving || manualMoving || manualDirty_)) {
            lowCutFilter_.setCoeffs(rbj::highpass(sampleRate_, lowCut_.current()));
            manualFilter_.setCoeffs(rbj::peak(sampleRate_, manualFreq_.current(), kManualQ, -manualDepth_.current()));
            manualDirty_ = lowCutMoving || manualMoving;
        }
        float s = x[i] * static_cast<float>(polarity_.next());
        if (lowCut_.current() > kLowCutOffHz || lowCutMoving) s = lowCutFilter_.process(s);
        if (manualDepth_.current() > 0.0 || manualMoving) s = manualFilter_.process(s);
        for (Notch& n : notches_) {
            if (n.applied.current() == 0.0 && !n.applied.isSmoothing()) continue;
            if (n.applied.isSmoothing()) n.dirty = true;
            n.applied.next();
            if (tick && n.dirty) {
                n.filter.setCoeffs(rbj::peak(sampleRate_, n.freq, notchQ_, -n.applied.current()));
                n.dirty = n.applied.isSmoothing();
            }
            s = n.filter.process(s);
        }
        y[i] = s;
        ring_[ringPos_] = s;
        if (++ringPos_ == fftSize_) ringPos_ = 0;
        ++samples_;
        if (++sinceHop_ == hop) {
            sinceHop_ = 0;
            if (mode_ == Mode::Live) analyse();
            updateNotches();
            publishMeters();
        }
    }
}

} // namespace hep::nodes
