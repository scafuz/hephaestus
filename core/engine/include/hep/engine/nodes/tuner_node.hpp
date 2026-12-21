#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <cstdint>

namespace hep::nodes {

// "hep.tuner" — chromatic tuner, mono pass-through with optional mute.
// Pitch detection is YIN on the input decimated to fs/4 (≈ 12 kHz): a new
// estimate every 512 decimated samples (~43 ms), range ~30 Hz (bass B0) to
// 1.5 kHz. The difference function is computed a few lags per process()
// call, so the audio thread never sees a CPU spike. Meters: "midi" (nearest
// MIDI note, −1 = no pitch), "cents" (−50..50), "freq" (Hz).
class TunerNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.tuner";
    enum Param : std::uint32_t { kMute = 0, kReference };
    enum Meter : std::uint32_t { kMeterMidi = 0, kMeterCents, kMeterFreq };

    static constexpr std::uint32_t kDecimation = 4;
    static constexpr std::uint32_t kWindow = 512;  // integration window (decimated samples)
    static constexpr std::uint32_t kMaxLag = 400;  // ≈ 30 Hz at 12 kHz
    static constexpr std::uint32_t kMinLag = 8;    // 1.5 kHz
    static constexpr std::uint32_t kFrame = 1024;  // ≥ kWindow + kMaxLag
    static constexpr std::uint32_t kHop = 512;
    static constexpr std::uint32_t kLagsPerCall = 48;

    TunerNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void push(float decimated) noexcept;
    void analyseSome() noexcept;
    void finish() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double referenceHz_ = 440.0;
    dsp::LinearSmoother gain_;
    // Decimation and capture.
    float accum_ = 0.0f;
    std::uint32_t accumCount_ = 0;
    std::array<float, kFrame> ring_{};
    std::uint32_t ringPos_ = 0;
    std::uint32_t sinceHop_ = 0;
    // Analysis of one frame, spread over calls.
    std::array<float, kFrame> frame_{};
    std::array<float, kMaxLag + 1> diff_{};
    std::uint32_t nextLag_ = 0; // 0 = idle
};

} // namespace hep::nodes
