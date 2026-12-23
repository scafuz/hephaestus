#pragma once

#include "hep/dsp/musical_scale.hpp"
#include "hep/dsp/pitch_tracker.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/sync_shifter.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.autotune" — pitch correction for a monophonic source (voice, lead
// lines), mono. The pitch tracker (YIN at fs/4, a new estimate every ≈ 3 ms)
// finds the pitch; the note of the key and scale nearest to its average over
// ≈ 150 ms (the centre of the vibrato, so a wide vibrato does not flip notes;
// a jump of ¾ semitone restarts it) becomes the target, with a little
// hysteresis; the correction glides there at the retune speed
// (0 ms = the hard, robotic effect) and a pitch-synchronous shifter applies it.
// Between notes and on unpitched sounds the last correction is held briefly,
// then released. The corrected signal lags the input by a few ms (the
// shifter's heads), so a dry/wet mix below 100 % sounds like a short doubler.
// Meters: "midi" (target note, −1 = none), "correction" (cents applied).
class AutotuneNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.autotune";
    enum Param : std::uint32_t { kKey = 0, kScale, kSpeed, kAmount, kMix, kLevel, kReference };
    enum Meter : std::uint32_t { kMeterNote = 0, kMeterCorrection };

    AutotuneNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void onEstimate() noexcept;
    void updateSpeed() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    int key_ = 0;
    dsp::Scale scale_ = dsp::Scale::Chromatic;
    double speedMs_ = 20.0;
    double amount_ = 1.0;
    double referenceHz_ = 440.0;
    dsp::PitchTracker tracker_;
    dsp::SyncShifter shifter_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother level_;
    int target_ = -1;          // MIDI note being corrected to
    double centre_ = -1.0;     // averaged pitch (MIDI) that picks the note: the middle of the vibrato
    std::uint64_t lastEstimate_ = 0;
    double wantedCents_ = 0.0; // correction the last estimate asked for
    double cents_ = 0.0;       // correction applied now (glides to wantedCents_)
    double glide_ = 1.0;       // per-sample one-pole coefficient (1 = instant)
    double periodSamples_ = 0.0;
    std::uint64_t holdLeft_ = 0; // samples to keep the correction after the pitch is lost
};

} // namespace hep::nodes
