#pragma once

// Logical graph ports ↔ physical device channels, for any audio interface.
//
// Graphs and presets always use the *logical* port numbering of the reference
// layout (spec §4): inputs 0 Guitar Hi-Z 1, 1 Guitar/Bass Hi-Z 2, 2-3 FX Return 1,
// 4-5 FX Return 2, 6-7 AUX; outputs 0-1 Main, 2-3 FX Send 1, 4-5 FX Send 2, 6-7 AUX.
// The order is also the priority order, so with no configuration ports are
// laid onto the device channels in order (auto mapping): any interface works
// out of the box — 2×2, 4×4, 8×8 or larger (extra channels stay free).
//
// To customise, in increasing priority:
//   1. a profile matching by channel count,
//   2. a profile matching by device name,
//   3. a profile matching one specific device (UID) — typically saved by the user,
//   4. per-run overrides ("in1=3,out3=none").

#include "hep/audio/device.hpp"
#include "hep/engine/graph_desc.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::audio {

inline constexpr std::uint32_t kReferencePorts = 8;

// Name of a logical port in the reference layout ("In 9", "Out 12" beyond it).
std::string referencePortName(bool isOutput, std::uint32_t port);

struct PortBinding {
    std::uint32_t port = 0;               // logical graph port, 0-based
    std::string name;                     // empty → reference name
    std::optional<std::uint32_t> channel; // physical channel, 0-based; empty = not used on this device
};

struct ProfileMatch {
    std::string uid;                            // exact device UID; most specific
    std::string nameContains;                   // case-insensitive
    std::optional<std::uint32_t> inputChannels; // exact count
    std::optional<std::uint32_t> outputChannels;

    bool empty() const noexcept { return uid.empty() && nameContains.empty() && !inputChannels && !outputChannels; }
};

struct IoProfile {
    std::string id;
    std::string name;
    ProfileMatch match;
    // Ports not listed keep the auto mapping (port i → channel i if it exists).
    std::vector<PortBinding> inputs;
    std::vector<PortBinding> outputs;
};

// Resolved mapping for one device. Index = logical port.
struct ChannelMap {
    static constexpr std::int32_t kUnbound = -1;

    std::string profileId; // "auto" when no profile matched
    std::vector<std::int32_t> inputs;  // port → device channel or kUnbound
    std::vector<std::int32_t> outputs;
    std::vector<std::string> inputNames;
    std::vector<std::string> outputNames;
};

struct ChannelMapResult {
    std::optional<ChannelMap> map; // empty when errors is non-empty
    std::vector<Diagnostic> errors;
    std::vector<Diagnostic> warnings;
};

// Matching profiles, most specific first (UID > name > channel count; ties keep
// list order). Profiles with an empty match rule never match.
std::vector<const IoProfile*> matchingProfiles(const std::vector<IoProfile>& profiles, const DeviceInfo& device);
const IoProfile* matchProfile(const std::vector<IoProfile>& profiles, const DeviceInfo& device);

// profile == nullptr → auto mapping. Errors: a port listed twice, or two output
// ports on one channel.
ChannelMapResult buildChannelMap(const IoProfile* profile, std::uint32_t graphInputs, std::uint32_t graphOutputs,
                                 std::uint32_t deviceInputs, std::uint32_t deviceOutputs);

// Per-run override of a single port.
struct PortOverride {
    bool isOutput = false;
    std::uint32_t port = 0;               // 0-based
    std::optional<std::uint32_t> channel; // 0-based; empty = unbind
};

// Parses "in1=3,in2=none,out3=4": 1-based ports and channels, as printed on the
// interface and shown in the UI. Errors are appended; returns what parsed.
std::vector<PortOverride> parsePortOverrides(std::string_view text, std::vector<Diagnostic>& errors);

// Applies overrides on top of a map. An output override takes its channel away
// from any other port (reported); an out-of-range channel is an error.
ChannelMapResult applyOverrides(const ChannelMap& map, const std::vector<PortOverride>& overrides,
                                std::uint32_t deviceInputs, std::uint32_t deviceOutputs);

// A profile that reproduces `map` exactly for this one device (match by UID),
// ready to be saved as the user's personal profile.
IoProfile profileForDevice(const ChannelMap& map, const DeviceInfo& device);

// The same map inside a device that holds this one's channels from an offset
// (a paired input/output device): bound channels move, unbound stay unbound.
ChannelMap shiftMap(const ChannelMap& map, std::uint32_t inputOffset, std::uint32_t outputOffset);

// Warnings for every connection that touches a port the device does not provide.
std::vector<Diagnostic> checkGraphAgainstMap(const GraphDesc& graph, const ChannelMap& map);

} // namespace hep::audio
