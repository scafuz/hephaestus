#pragma once

// NamProcessor — real-time wrapper around a NeuralAmpModelerCore model
// (A1 and A2 WaveNet, SlimmableContainer of WaveNets).
//
// Threading:
//   - create(): control thread. Parses and validates the .nam JSON before any
//     large allocation, builds the model, prepares it for `maxBlock` frames,
//     prewarms it. Never throws: failures come back as an error string.
//   - process(), reset(), latencySamples(), metadata(): audio thread safe — no
//     allocation, no locks, no I/O.
//
// Sample rate: NAM models are trained at a fixed rate (48 kHz in practice). When
// the host runs at another rate, the model runs inside a fixed-latency polyphase
// resampler (FixedLatencyResampler, host → model → host): latencySamples() is then
// the constant delay of the whole chain, 0 at the model rate.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace hep::dsp {

enum class NamFamily { A1, A2 };

struct NamMetadata {
    std::string architecture;     // top-level "architecture": "WaveNet" | "SlimmableContainer"
    std::string version;          // .nam file format version, e.g. "0.5.4"
    NamFamily family = NamFamily::A1;
    double sampleRate = 48000.0;  // training rate (48 kHz assumed when the file has none)
    bool sampleRateKnown = false; // false: the file has no "sample_rate"
    std::optional<double> loudnessDb;
    std::optional<double> inputLevelDbu;  // dBu RMS for a 0 dBFS-peak sine at the input
    std::optional<double> outputLevelDbu; // dBu RMS for a 0 dBFS-peak sine at the output
    std::string name;
    std::string modeledBy;
    std::string gearMake;
    std::string gearModel;
    std::string gearType;
    std::string toneType;
};

class NamProcessor {
public:
    static constexpr std::uint32_t kMaxBlockLimit = 8192;
    static constexpr std::size_t kMaxFileBytes = 64u * 1024u * 1024u;

    struct CreateResult {
        std::unique_ptr<NamProcessor> processor; // null on failure
        std::string error;                       // empty on success
    };

    // `namJson` is the CONTENT of a .nam file (not a path).
    static CreateResult create(std::string_view namJson, double hostSampleRate, std::uint32_t maxBlock);

    ~NamProcessor();
    NamProcessor(const NamProcessor&) = delete;
    NamProcessor& operator=(const NamProcessor&) = delete;

    // Mono in → mono out, any 1 ≤ frames ≤ maxBlock (larger blocks are split).
    // `in` and `out` may alias.
    void process(const float* in, float* out, std::uint32_t frames) noexcept;

    // Back to the freshly-loaded state (prewarmed model, settled resampler).
    void reset() noexcept;

    std::uint32_t latencySamples() const noexcept;
    const NamMetadata& metadata() const noexcept;
    double hostSampleRate() const noexcept;
    std::uint32_t maxBlock() const noexcept;

private:
    struct Impl;
    explicit NamProcessor(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace hep::dsp
