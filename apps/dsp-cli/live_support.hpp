#pragma once

// Live-audio helpers shared by `run` and `serve`, on any hep::audio::AudioSystem.

#include "cli_common.hpp"

#include "hep/audio/audio_callback.hpp"
#include "hep/audio/audio_system.hpp"
#include "hep/audio/device.hpp"
#include "hep/audio/io_profile.hpp"
#include "hep/audio/loop_player.hpp"
#include "hep/audio/port_router.hpp"
#include "hep/audio/safety_ramp.hpp"

#include <memory>
#include <optional>
#include <vector>


namespace hep::cli {

void printDiagnostics(const char* title, const std::vector<Diagnostic>& ds);

// SIGINT/SIGTERM/SIGHUP set a flag instead of killing the process, so streams
// are stopped and devices restored on the way out.
void installSignalHandlers();
bool stopRequested();
void requestStop(); // the same as a signal: loops return, streams stop, devices are restored
void clearStop();   // before serving again in the same process

// Negotiated device + resolved port map for a graph with the given port counts.
struct Setup {
    audio::StreamConfig config;
    audio::ChannelMap map;
    std::vector<Diagnostic> notes;
    // Inputs and outputs on two devices: the pair joining them. Must outlive
    // the stream opened on config.device.
    std::unique_ptr<audio::DevicePair> pair;
};

// Device selection (--device, --sr, --strict-sr, --block), profiles (--profiles)
// and overrides (--map). Prints diagnostics; empty on failure.
// outputOnly: inputs come from a file, any device with outputs will do;
// defaultRate applies when --sr is not given (0 = automatic: 48 kHz when the
// device has it, else its own rate).
std::optional<Setup> resolveSetup(audio::AudioSystem& system, const Args& args, std::uint32_t graphInputs,
                                  std::uint32_t graphOutputs, bool outputOnly = false, double defaultRate = 0.0);

// Same, for an explicit request (runtime device changes): only profiles and
// --map come from args. Errors are printed and appended to `errors`. With
// request.inputDevice set (exact uids), the two devices are paired.
std::optional<Setup> negotiateSetup(audio::AudioSystem& system, const Args& args, const audio::StreamRequest& request,
                                    std::uint32_t graphInputs, std::uint32_t graphOutputs,
                                    std::vector<Diagnostic>& errors);

inline constexpr double kSafetyHoldMs = 200.0; // outputs muted while the stream settles
inline constexpr double kSafetyRampMs = 300.0;

// Device callback: device channels → logical ports → engine → device channels.
class LiveHost final : public audio::AudioCallback {
public:
    explicit LiveHost(Engine& engine) : engine_(engine) {}

    // Control thread, before prepare(): the first player->numChannels() input
    // ports play the loop instead of the device inputs. Must outlive the stream.
    void setPlayer(audio::LoopPlayer* player) noexcept { player_ = player; }

    void prepare(const audio::ChannelMap& map, std::uint32_t devIn, std::uint32_t devOut, std::uint32_t maxFrames,
                 double sampleRate) {
        router_.prepare(map, devIn, devOut, maxFrames);
        ramp_.prepare(sampleRate, kSafetyHoldMs, kSafetyRampMs);
        inputs_.assign(router_.numPortInputs(), nullptr);
    }

    void process(const float* const* in, std::uint32_t, float* const* out, std::uint32_t numOut,
                 std::uint32_t frames) noexcept override {
        router_.route(in, out, frames);
        const float* const* inputs = router_.portInputs();
        if (player_ != nullptr) {
            player_->render(frames);
            for (std::uint32_t p = 0; p < inputs_.size(); ++p) {
                inputs_[p] = p < player_->numChannels() ? player_->channel(p) : router_.portInputs()[p];
            }
            inputs = inputs_.data();
        }
        engine_.process(inputs, router_.numPortInputs(), router_.portOutputs(), router_.numPortOutputs(), frames);
        ramp_.apply(out, numOut, frames);
    }

private:
    Engine& engine_;
    audio::PortRouter router_;
    audio::SafetyRamp ramp_;
    audio::LoopPlayer* player_ = nullptr;
    std::vector<const float*> inputs_;
};

} // namespace hep::cli
