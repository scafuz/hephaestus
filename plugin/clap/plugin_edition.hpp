// Which plugin this build is (ADR-0005, ADR-0006 §5): Hephaestus, the rig
// editor, or Hephaestus LIVE, the mixing console. The same sources build both;
// HEP_PLUGIN_LIVE picks the LIVE page, start graph, show library and MIDI file.
#pragma once

#include "desktop_resources.hpp"

namespace hep::plugin {

#if defined(HEP_PLUGIN_LIVE)
inline constexpr desktop::Edition kEdition = desktop::Edition::Live;
inline constexpr const char* kPluginId = "io.github.scafuz.hephaestus.live";
inline constexpr const char* kPluginName = "Hephaestus LIVE";
inline constexpr const char* kPluginDescription = "Mixing console for live sound: channel strips, buses, FX and inserts";
inline constexpr const char* kPluginMidiFile = "plugin-live-midi.json";
#else
inline constexpr desktop::Edition kEdition = desktop::Edition::Rig;
inline constexpr const char* kPluginId = "io.github.scafuz.hephaestus";
inline constexpr const char* kPluginName = "Hephaestus";
inline constexpr const char* kPluginDescription = "Multi-effect for guitar and bass: amps, NAM, IRs and effects on a graph";
inline constexpr const char* kPluginMidiFile = "plugin-midi.json";
#endif

} // namespace hep::plugin
