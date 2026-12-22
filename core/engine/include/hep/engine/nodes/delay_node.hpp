#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/delay_parts.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.delay" — mono (or stereo) in, stereo out. Models: Digital (clean,
// damped repeats), Tape (saturation, wow/flutter, head loss), Analog (BBD:
// dark, gritty, subtle modulation), Multitap (four taps), Reverse (backwards
// windows), Dual (two lines, R at time × ratio). Feedback loop with LPF/HPF
// and a soft limiter (feedback up to 110 %: self-oscillation that stays
// bounded), ducking with threshold and release, wet width, ping-pong, tempo
// sync. Time changes crossfade on Digital, Multitap and Dual (no pitch bend)
// and glide on Tape, Analog and Reverse (the tape-warp sound). Wow, flutter
// and Modulation mix sine and smooth random motion, independently on L and R.
// The Analog (BBD) bandwidth falls as the time grows. Mix keeps the dry at
// unity up to 50 % (dsp::mixGains); Kill Dry removes it. Model changes fade
// out / swap / fade in. Tail: until repeats die.
class DelayNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.delay";
    enum Param : std::uint32_t {
        kModel = 0,
        kTimeMs,
        kFeedback,
        kTone,
        kHpf,
        kMix,
        kSaturation,
        kWow,
        kFlutter,
        kDucking,
        kWidth,
        kPingPong,
        kRatio,
        kSync,
        kDivision,
        kKillDry,
        kModulation,
        kDuckThreshold,
        kDuckRelease,
    };
    enum Model : std::uint32_t { kDigital = 0, kTape, kAnalog, kMultitap, kReverse, kDual };
    static constexpr double kMaxTimeMs = 2000.0;
    static constexpr double kMaxBufferSeconds = 8.2; // Reverse at 4 s (sync 1/1 at 60 BPM) reads 2·(W + fade)

    explicit DelayNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;

private:
    struct Frame {
        double from; // delay time in samples, outgoing head (crossfade)
        double to;   // delay time in samples, current head
        float fade;  // 0 = from, 1 = to
        double modL; // modulation offsets, samples
        double modR;
        float fb;    // feedback gain
        float xl;    // input left
        float xr;    // input right
    };
    struct Mod {
        double l;
        double r;
    };
    struct Wet {
        float l;
        float r;
    };

    void updateFilters() noexcept;
    void updateTimeTarget() noexcept;
    void clearModelState() noexcept;
    Mod modulation() noexcept;
    Frame nextFrame(std::uint32_t model, float xl, float xr) noexcept;
    float duckGain(float xl, float xr) noexcept;
    static float tap(const dsp::ClearableDelay& line, const Frame& f, double scale, double mod) noexcept;
    Wet processModel(std::uint32_t model, const Frame& f) noexcept;
    Wet processLine(std::uint32_t model, const Frame& f) noexcept; // Digital, Tape, Analog
    Wet processMultitap(const Frame& f) noexcept;
    Wet processReverse(const Frame& f) noexcept;
    Wet processDual(const Frame& f) noexcept;
    float writeSample(std::uint32_t model, float x) const noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    dsp::ClearableDelay left_;
    dsp::ClearableDelay right_;
    dsp::LoopFilter loopL_;
    dsp::LoopFilter loopR_;
    dsp::DarkFilter darkL_; // Tape head loss / Analog BBD filter, on the read signal
    dsp::DarkFilter darkR_;
    dsp::ReverseReader reverse_;
    dsp::EnvelopeFollower ducker_;
    dsp::Lfo wowLfo_;
    dsp::Lfo flutterLfo_;
    dsp::Lfo modLfoL_, modLfoR_;
    dsp::SmoothRandom wowRandomL_, wowRandomR_, flutterRandomL_, flutterRandomR_, modRandomL_, modRandomR_;
    dsp::TimeCrossfade crossfade_;
    dsp::ControlRate control_;
    dsp::ModelSwitch switch_;
    dsp::LinearSmoother timeSamples_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother ratio_;
    dsp::LinearSmoother width_;
    dsp::LinearSmoother wow_;
    dsp::LinearSmoother flutter_;
    dsp::LinearSmoother modulation_;
    double toneHz_ = 3500.0;
    double hpfHz_ = 20.0;
    double timeMs_ = 380.0;
    double tempoBpm_ = 120.0;
    float saturation_ = 0.0f;  // 0..1
    float duckDepth_ = 1.0f;   // wet gain at full ducking (1 = off)
    float duckFloor_ = 0.01f;  // input level where ducking starts...
    double duckReleaseMs_ = 250.0;
    bool killDry_ = false;
    std::uint32_t division_ = 3;
    bool sync_ = false;
    bool pingPong_ = false;
};

} // namespace hep::nodes
