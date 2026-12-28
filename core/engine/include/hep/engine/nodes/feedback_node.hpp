#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/fft.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace hep::nodes {

// "hep.feedback" — feedback suppressor for amplified acoustic instruments, mono.
//
// Automatic part: the output is analysed with an FFT (bins of 12 Hz or less,
// a frame every ~43 ms). Feedback is a peak that stands far above its
// neighbours, has no harmonics or subharmonics (a played note has them),
// lasts, and does not decay (a plucked string does). Each one found gets a
// narrow notch: 6 dB first, 3 dB deeper every time it persists, up to the
// maximum depth. Eight notches; when all are in use the one triggered least
// recently is retuned. Live: notches fade once feedback has been gone for the
// release time. Fixed: the notches stay, no new ones are searched (after a
// soundcheck). Off: notches bypassed but remembered.
//
// Manual part, like an acoustic preamp: polarity, low cut, a notch for the
// body resonance. Chain: polarity → low cut → manual notch → auto notches.
// Meters: "notches" (in use), "freq" (last feedback found, Hz), "cut" (the
// deepest cut, dB ≤ 0). No latency; the FFT runs on the audio thread on a
// buffer allocated in prepare().
class FeedbackNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.feedback";
    enum Param : std::uint32_t {
        kMode = 0, kSensitivity, kDepth, kClear,
        kWidth, kRelease,
        kPhase, kLowCut, kNotchFreq, kNotchDepth,
    };
    enum Meter : std::uint32_t { kMeterNotches = 0, kMeterFreq, kMeterCut };
    enum class Mode : std::uint8_t { Live, Fixed, Off };

    static constexpr std::uint32_t kNotches = 8;
    static_assert(kNotches <= Analysis::kMarks, "every notch has a mark");
    static constexpr std::uint32_t kTracks = 16;     // peaks followed from frame to frame
    static constexpr std::uint32_t kCandidates = 24; // peaks examined per frame

    FeedbackNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    const Analysis* analysis() const noexcept override { return &analysis_; }

private:
    struct Notch {
        double freq = 0.0;
        double depthDb = 0.0;        // what feedback asked for (≥ 0)
        dsp::LinearSmoother applied; // the cut in effect, dB ≥ 0
        double lastTrigger = 0.0;    // seconds
        double pendingFreq = 0.0;    // retune once the cut has faded (0 = none)
        dsp::Biquad filter;
        bool dirty = false;
        bool inUse() const noexcept { return depthDb > 0.0 || pendingFreq > 0.0; }
    };
    struct Track {
        bool active = false;
        bool seen = false;
        float bin = 0.0f;
        std::uint32_t frames = 0;
        float first = 0.0f; // level when the current window started, dB
        float last = 0.0f;
    };
    struct Peak {
        float bin;   // interpolated
        float level; // dB, 0 = a full-scale sine
    };
    struct Thresholds {
        float floorDb, neighbourDb, harmonicDb, decayDb;
        std::uint32_t frames;
    };

    Thresholds thresholds() const noexcept;
    void analyse() noexcept;
    std::uint32_t findPeaks(std::array<Peak, kCandidates>& peaks, const Thresholds& t) const noexcept;
    bool isolated(std::uint32_t k, float level, const Thresholds& t) const noexcept;
    void follow(const std::array<Peak, kCandidates>& peaks, std::uint32_t count, const Thresholds& t) noexcept;
    void trigger(double hz) noexcept;
    std::optional<std::uint32_t> notchNear(double hz) const noexcept;
    void startNotch(Notch& n, double hz) noexcept;
    void updateNotches() noexcept;
    void publishMeters() noexcept;
    void publishAnalysis() noexcept;
    void forgetAll() noexcept;
    double now() const noexcept { return static_cast<double>(samples_) / sampleRate_; }
    float levelAt(std::uint32_t k) const noexcept { return spectrum_[k]; }

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    Mode mode_ = Mode::Live;
    double sensitivity_ = 0.5;
    double maxDepthDb_ = 18.0;
    double notchQ_ = 14.4;
    double releaseSeconds_ = 60.0;
    std::uint64_t samples_ = 0;

    // Manual part.
    dsp::LinearSmoother polarity_;
    dsp::LinearSmoother lowCut_;
    dsp::LinearSmoother manualFreq_;
    dsp::LinearSmoother manualDepth_;
    dsp::Biquad lowCutFilter_;
    dsp::Biquad manualFilter_;
    bool manualDirty_ = true;

    std::array<Notch, kNotches> notches_{};
    std::array<Track, kTracks> tracks_{};
    dsp::ControlRate control_;

    // Analysis.
    std::optional<dsp::RealFft> fft_;
    dsp::AlignedFloats ring_, frame_, bins_, window_;
    std::array<float, 8193> spectrumStore_{}; // up to a 16384-point FFT
    float* spectrum_ = spectrumStore_.data();
    std::uint32_t fftSize_ = 4096;
    std::uint32_t ringPos_ = 0;
    std::uint32_t sinceHop_ = 0;
    float levelOffsetDb_ = 0.0f;
    std::uint32_t loBin_ = 0, hiBin_ = 0;

    // Display: each band's bins (first, end), refreshed every analysis hop.
    Analysis analysis_;
    std::array<std::uint32_t, Analysis::kBands + 1> bandEdges_{};
};

} // namespace hep::nodes
