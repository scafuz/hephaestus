#pragma once

// The audio setup the user chose last (device, paired input, rate, buffer),
// remembered per device in a small JSON file so that a restart with the same
// interface opens it as it was. Control thread only.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace hep::control {

struct AudioChoice {
    std::string device;      // output device uid ("hep.sim" = simulation)
    std::string inputDevice; // paired input device uid; empty = the device itself
    double sampleRate = 0.0;
    std::uint32_t bufferFrames = 0;
};

class AudioMemory {
public:
    static constexpr std::size_t kMaxDevices = 32;

    // Reads the file if it exists (a broken one is reported on stderr and
    // ignored); empty path = nothing is ever saved (tests, tools).
    explicit AudioMemory(std::filesystem::path file);

    // <config>/audio.json.
    static std::filesystem::path defaultFile();

    std::optional<AudioChoice> last() const;
    std::optional<AudioChoice> forDevice(const std::string& device) const;

    // Stores the choice as the last one and as its device's setup, then saves.
    // False when the choice is invalid or the file could not be written.
    bool remember(const AudioChoice& choice);

private:
    bool save() const;

    std::filesystem::path file_;
    std::vector<AudioChoice> devices_; // most recent last
};

} // namespace hep::control
