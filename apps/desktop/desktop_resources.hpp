#pragma once

// What the desktop app's WebView may load: files of the editor, copied into
// the app (Resources/ui on macOS, ui next to the .exe on Windows), and the
// start page that opens the editor on the in-process server.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace hep::desktop {

// The file a page path ("/editor/index.html?x") names inside `root`; empty when
// the path is malformed or would leave `root` (.., backslashes, NUL, encoded tricks).
std::optional<std::filesystem::path> resourceFile(const std::filesystem::path& root, std::string_view urlPath);

// MIME type from the file extension (case-insensitive).
std::string mimeType(const std::filesystem::path& file);

// The two desktop apps built from the same sources (ADR-0005): Hephaestus, the
// rig editor, and Hephaestus LIVE, the mixing console. Each has its own page,
// window, start graph, library folder and MIDI settings, so they never mix.
enum class Edition { Rig, Live };

struct EditionInfo {
    const char* windowTitle;
    const char* page;        // the page the app opens, inside ui/
    const char* startGraph;  // in Resources/graphs
    const char* libraryDir;  // next to the block presets folder: rigs or shows
    const char* midiFile;    // the MIDI settings file name, in the config folder
    const char* audioFile;   // the remembered audio setup, in the config folder
};

EditionInfo editionInfo(Edition edition);

// "/": a page that moves on to `page` (e.g. "editor/index.html") with the server's address and token.
std::string startPage(int port, const std::string& token, const std::string& page);

} // namespace hep::desktop
