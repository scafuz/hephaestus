#pragma once

// The audio side as the protocol sees it: what is running (hello, setup), what
// else could run (device.list) and how to switch while serving (device.select).
// The server implements it over the real backend (CoreAudio, simulation); the
// protocol stays platform-neutral.

#include "hep/engine/compiled_graph.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace hep::control {

// Facts about the running stream, sent in "hello".
struct ServerInfo {
    std::string mode;   // "live", "play" or "sim"
    std::string device; // device name, empty in sim
    double sampleRate = 0.0;
    std::uint32_t bufferFrames = 0;
};

inline constexpr std::uint32_t kMaxRequestBufferFrames = 8192;
inline constexpr double kMaxRequestSampleRate = 768000.0;

struct AudioRequest {
    std::string device;             // uid from device.list ("hep.sim" = simulation)
    double sampleRate = 0.0;        // 0 = automatic (48 kHz when the device has it, else its own)
    std::uint32_t bufferFrames = 0; // 0 = keep the current size
    std::string inputDevice{};      // inputs from another device (paired); empty = `device` itself
};

struct AudioSwitch {
    bool ok = false;
    std::string code;    // error code when !ok
    std::string message; // error text when !ok
    std::vector<Diagnostic> notes; // adaptations made (rate, buffer, mapping), or error details
    bool changed = false;          // a new stream runs (even after a failure: the previous one reopened, or the simulation)
};

class AudioHost {
public:
    virtual ~AudioHost() = default;
    virtual ServerInfo info() const = 0;
    // The negotiated stream setup document, or "null".
    virtual std::string setupJson() const = 0;
    // {"devices": [...device documents...], "current": "<output uid>", "currentInput": "<input uid>"}.
    virtual std::string devicesJson() = 0;
    // Control thread. Stops the stream, opens the requested one (the current
    // graph is recompiled for its rate and block size) and starts it. On
    // failure the previous stream keeps running, or is reopened.
    virtual AudioSwitch select(const AudioRequest& request) = 0;
};

// A host that cannot switch: what tools and tests get when they only know the
// running stream. Lists no devices and refuses device.select.
class FixedAudioHost final : public AudioHost {
public:
    FixedAudioHost(ServerInfo info, std::string setupJson) : info_(std::move(info)), setup_(std::move(setupJson)) {}
    ServerInfo info() const override { return info_; }
    std::string setupJson() const override { return setup_; }
    std::string devicesJson() override { return R"({"devices":[],"current":"","currentInput":""})"; }
    AudioSwitch select(const AudioRequest&) override {
        return {false, "unsupported", "this host cannot change the audio device", {}, false};
    }

private:
    ServerInfo info_;
    std::string setup_;
};

} // namespace hep::control
