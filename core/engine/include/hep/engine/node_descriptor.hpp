#pragma once

// Declarative description of a node type: ports, parameters and meters. The
// MIDI registry, host macro slots, JSON schema and the UI are all derived from
// this, so no parameter is ever wired by hand in a host (spec §7.2), and a new
// or changed effect needs no protocol change: the UI builds the module panel
// from the descriptor (or a hand-made panel keyed by typeId uses the same data).

#include "hep/engine/asset.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep {

inline constexpr std::uint32_t kMaxNodeMeters = 4;

enum class ParamType : std::uint8_t { Continuous, Bool, Enum, Trigger };

// How a control's travel maps to the value: Logarithmic for Hz, ms, ratios
// (requires min > 0).
enum class ParamTaper : std::uint8_t { Linear, Logarithmic };

struct ParamDescriptor {
    std::string id;   // stable: never rename once released (presets and MIDI maps reference it)
    std::string name; // display name
    std::string unit; // "dB", "Hz", "ms", "%", "" ...
    ParamType type = ParamType::Continuous;
    double minValue = 0.0;
    double maxValue = 1.0;
    double defaultValue = 0.0;
    double smoothingMs = 0.0;
    bool automatable = true;
    std::vector<std::string> enumLabels; // only for ParamType::Enum: value i ↔ label i
    ParamTaper taper = ParamTaper::Linear;
    double step = 0.0;       // 0 = continuous
    std::uint32_t decimals = 1; // display precision
    std::string group;       // panel section, e.g. "Tone", "Advanced"; empty = main
    std::string description; // one line, for tooltips and the device display

    bool contains(double v) const noexcept { return v >= minValue && v <= maxValue; }

    ParamDescriptor withTaper(ParamTaper t) const { return with([&](ParamDescriptor& p) { p.taper = t; }); }
    ParamDescriptor withStep(double s) const { return with([&](ParamDescriptor& p) { p.step = s; }); }
    ParamDescriptor withDecimals(std::uint32_t d) const { return with([&](ParamDescriptor& p) { p.decimals = d; }); }
    ParamDescriptor withGroup(std::string g) const { return with([&](ParamDescriptor& p) { p.group = std::move(g); }); }
    ParamDescriptor withDescription(std::string d) const {
        return with([&](ParamDescriptor& p) { p.description = std::move(d); });
    }

private:
    template <typename F> ParamDescriptor with(F&& change) const {
        ParamDescriptor copy = *this;
        change(copy);
        return copy;
    }
};

ParamDescriptor continuousParam(std::string id, std::string name, std::string unit, double minValue,
                                double maxValue, double defaultValue, double smoothingMs);
ParamDescriptor boolParam(std::string id, std::string name, bool defaultValue, double smoothingMs);
ParamDescriptor enumParam(std::string id, std::string name, std::vector<std::string> labels,
                          std::uint32_t defaultIndex);
ParamDescriptor triggerParam(std::string id, std::string name);

enum class MeterKind : std::uint8_t {
    Level,         // dBFS, e.g. a sidechain level
    GainReduction, // dB ≤ 0, drawn from the top
    Value,         // any unit (tuner cents, LFO phase, ...)
};

// A value the node publishes for the UI (Node::setMeter), read at telemetry rate.
struct MeterDescriptor {
    std::string id;
    std::string name;
    std::string unit;
    MeterKind kind = MeterKind::Value;
    double minValue = 0.0;
    double maxValue = 1.0;
};

// A file the node can use (graph "assets": {"<id>": "sha256:…"}). Optional:
// a node without its asset must still run (usually it passes audio through).
struct AssetSlotDescriptor {
    std::string id;   // stable, like a parameter id
    std::string name; // display name
    AssetKind kind = AssetKind::ImpulseResponse;
    std::string description;
};

enum class PortRole : std::uint8_t { Main, Aux };

struct NodeDescriptor {
    std::string typeId;   // stable, e.g. "hep.gain"
    std::string name;     // display name
    std::string category; // "utility", "filter", "dynamics", ...
    std::uint32_t version = 1; // bump when params change: presets carry it for migration
    std::string description;
    std::uint32_t numInputs = 0;  // mono channel ports
    std::uint32_t numOutputs = 0; // mono channel ports
    // Largest config "channels" the type accepts (1 = fixed layout). With
    // channels = 2 a mono-input node takes a stereo pair.
    std::uint32_t maxChannels = 1;
    std::vector<std::string> inputNames;  // optional, e.g. {"L", "R"}; empty = "In N"
    // Optional, one per input: Main carries the signal the block works on (a stereo pair when
    // there are two), Aux is a separate signal it listens to (a vocoder's voice, a key input).
    // Empty = every input is Main. The first input is always Main.
    std::vector<PortRole> inputRoles;
    std::vector<std::string> outputNames;
    std::vector<ParamDescriptor> params;
    std::vector<MeterDescriptor> meters; // at most kMaxNodeMeters
    std::vector<AssetSlotDescriptor> assets;

    bool hasAssetSlot(std::string_view slotId) const noexcept {
        for (const auto& a : assets) {
            if (a.id == slotId) return true;
        }
        return false;
    }

    std::optional<std::uint32_t> findParam(std::string_view paramId) const noexcept {
        for (std::uint32_t i = 0; i < params.size(); ++i) {
            if (params[i].id == paramId) {
                return i;
            }
        }
        return std::nullopt;
    }
};

// Consistency problems of a descriptor (empty = valid): ranges, defaults,
// tapers, enum labels, meter count, duplicate ids. Checked by the tests for
// every built-in node, and usable for third-party nodes at registration.
std::vector<std::string> checkDescriptor(const NodeDescriptor& descriptor);

} // namespace hep
